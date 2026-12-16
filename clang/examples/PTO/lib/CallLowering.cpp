// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "Lowering.h"
#include <algorithm>

namespace pto_frontend {
bool marked(const FunctionDecl *F, llvm::StringRef Name) {
  for (auto *A : F->specific_attrs<AnnotateAttr>())
    if (A->getAnnotation() == Name)
      return true;
  return false;
}

const Operation *resolve(const FunctionDecl *F) {
  static constexpr Operation Ops[] = {
#define PTO_OP(K, Count, A, N, M) {Operation::K, Count, A, N, M},
#include "Operations.def"
#undef PTO_OP
  };
  static_assert(
      [] {
        for (const auto &Op : Ops)
          if (Op.Arity !=
              ((Op.Form == Operation::Unary || Op.Form == Operation::Reduce)
                   ? 2u
                   : 3u))
            return false;
        return true;
      }(),
      "operation arity must agree with the registered operand form");
  auto Name = F->getQualifiedNameAsString();
  for (const auto &Op : Ops)
    if (Name == Op.Name && marked(F, Op.Annotation))
      return &Op;
  return nullptr;
}

static bool writable_target(const Expr *E, const Scope &Env) {
  const ValueDecl *D = reference(E);
  if (auto *P = dyn_cast_or_null<ParmVarDecl>(D))
    return !P->getType().getNonReferenceType().isConstQualified();
  return !D || !Env.ReadOnly.count(D);
}

static const char *primitiveDestProblem(const FunctionDecl *F) {
  QualType T = F->getParamDecl(0)->getType();
  QualType B = T;
  if (T->isReferenceType())
    B = T.getNonReferenceType();
  else if (T->isPointerType())
    B = T->getPointeeType();
  if (B.isVolatileQualified())
    return "unsupported primitive signature: volatile destination";
  if (B.isConstQualified())
    return "cannot write through a const tile destination";
  return nullptr;
}

static bool hasVolatileParameter(const FunctionDecl *F) {
  for (auto *P : F->parameters()) {
    QualType T = P->getType();
    QualType B = T;
    if (T->isReferenceType())
      B = T.getNonReferenceType();
    else if (T->isPointerType())
      B = T->getPointeeType();
    if (B.isVolatileQualified())
      return true;
  }
  return false;
}

bool Lowering::call(const CallExpr *E, Scope &Env) {
  auto *F = E->getDirectCallee();
  if (!F || isa<CXXMethodDecl>(F) || F->isVariadic() ||
      !F->getReturnType()->isVoidType() || E->getNumArgs() != F->getNumParams())
    return error(E, "unsupported call: expected a direct void function");
  auto *Op = resolve(F);
  if (!Op)
    return helper(E, F, Env);
  if (E->getNumArgs() != Op->Arity || F->hasBody())
    return error(E, "unsupported primitive signature");
  if (const char *Msg = primitiveDestProblem(F))
    return error(E, Msg);
  if (hasVolatileParameter(F))
    return error(E, "unsupported primitive signature: volatile parameter");
  switch (Op->Form) {
  case Operation::Load:
  case Operation::Store:
    return transfer(E, *Op, Env);
  case Operation::Unary:
  case Operation::Binary:
  case Operation::Reduce:
  case Operation::Broadcast:
    return compute(E, *Op, Env);
  }
  return error(E, "unsupported operation");
}

bool Lowering::transfer(const CallExpr *E, const Operation &Op, Scope &Env) {
  bool Store = Op.Form == Operation::Store;
  if (!Env.Index || reference(E->getArg(2)) != Env.Index)
    return error(E, "unsupported block index: use the current loop variable");
  auto T = Env.lookup(E->getArg(Store ? 1 : 0));
  auto Base = pointerBase(E->getArg(Store ? 0 : 1), Env);
  if (!T || !Base ||
      (Base->Form != Param::Buffer && (Store || Base->Form != Param::Input)))
    return error(
        E, "unsupported transfer: expected tile and compatible GM pointer");
  if (T->Type.RowScalar)
    return error(E, "RowValues is local reduction storage only");
  if (Base->DType != T->Type.DType)
    return error(E, "GM and tile dtype mismatch");
  if (!Store && !writable_target(E->getArg(0), Env))
    return error(E, "cannot load into a const tile reference");
  if (Store) {
    if (!Env.Initialized.count(T->Id))
      return error(E, "uninitialized tile in store");
    HasStore = true;
  } else {
    Env.Initialized.insert(T->Id);
  }
  IR.transfer(Op.Mnemonic, Store, *T, Base->SSA);
  return true;
}

bool Lowering::compute(const CallExpr *E, const Operation &Op, Scope &Env) {
  auto D = Env.lookup(E->getArg(0));
  if (!D)
    return error(E, "expected tile destination");
  if (!writable_target(E->getArg(0), Env))
    return error(E, "cannot write through a const tile destination");
  std::vector<Tile> Inputs;
  for (unsigned I = 1; I < Op.Arity; ++I) {
    auto T = Env.lookup(E->getArg(I));
    if (!T)
      return error(E, "expected tile input");
    const bool Reduce = Op.Form == Operation::Reduce;
    const bool Broadcast = Op.Form == Operation::Broadcast;
    if (D->Type.RowScalar != Reduce ||
        T->Type.RowScalar != (Broadcast && I == 2))
      return error(E, "incorrect RowValues operand role");
    if (Reduce || Broadcast) {
      if (T->Type.Rows != D->Type.Rows)
        return error(E, "row count mismatch");
      if (T->Type.DType != Element::F32 || D->Type.DType != Element::F32)
        return error(E, "row operations require f32");
    }
    if (!Reduce && !(Broadcast && I == 2) && !(D->Type == T->Type))
      return error(E, "expected matching tile types");
    if (!Env.Initialized.count(T->Id))
      return error(E, "uninitialized tile in elementwise operation");
    Inputs.push_back(*T);
  }
  // PTOAS 0.79 A5 TileLib expects an explicit scratch operand for row
  // reductions. This is workspace, not another initialized source.
  if (Op.Form == Operation::Reduce)
    Inputs.push_back(IR.allocate(Inputs.front().Type));
  // Reduction writes only column zero. Expand that scalar explicitly: a
  // block broadcast would also consume uninitialized padding lanes on A5.
  if (Op.Form == Operation::Broadcast) {
    Tile Expanded = IR.allocate(D->Type);
    IR.compute("pto.trowexpand", Expanded, {Inputs.back()});
    Inputs.back() = Expanded;
  }
  IR.compute(Op.Mnemonic, *D, Inputs);
  Env.Initialized.insert(D->Id);
  return true;
}

bool Lowering::helper(const CallExpr *E, const FunctionDecl *F, Scope &Env) {
  const FunctionDecl *Def = nullptr;
  auto *Body = F->getBody(Def);
  if (!Body || !Def || !isa<CompoundStmt>(Body))
    return error(
        E, "unsupported call: unknown primitive or missing helper definition");
  if (std::find(Stack.begin(), Stack.end(), Def) != Stack.end())
    return error(E, "recursive helper is unsupported");
  if (Stack.size() >= 32)
    return error(E, "helper expansion depth exceeds 32");
  Scope Local;
  Local.Index = Env.Index;
  Local.Initialized = Env.Initialized;
  for (unsigned I = 0; I < E->getNumArgs(); ++I) {
    auto *P = Def->getParamDecl(I);
    const Expr *A = E->getArg(I);
    if (auto T = Env.lookup(A)) {
      if (!P->getType()->isLValueReferenceType() ||
          P->getType().getNonReferenceType().isVolatileQualified())
        return error(E, "unsupported helper argument: tile requires a "
                        "non-volatile reference parameter");
      Local.Tiles[P] = *T;
      continue;
    }
    if (Env.Index && reference(A) == Env.Index) {
      QualType PT = P->getType();
      if (PT.isVolatileQualified() || PT->isReferenceType() ||
          !C.hasSameType(PT.getUnqualifiedType(), C.LongTy))
        return error(E, "unsupported helper argument: loop index requires a "
                        "long value parameter");
      Local.Index = P;
      continue;
    }
    auto Kind = parameter(C, P->getType());
    if (!Kind)
      return error(E, "unsupported helper argument: parameter type is "
                      "unsupported");
    if (Kind->Form == Param::Count || Kind->Form == Param::Scalar) {
      auto V = indexValue(A, Env);
      if (!V)
        return error(E, "unsupported helper argument: expected a long scalar "
                        "expression");
      Local.IndexValues[P] = *V;
      continue;
    }
    if (Kind->Form == Param::Predicate) {
      auto V = condition(A, Env);
      if (!V)
        return error(E, "unsupported helper argument: expected a bool "
                        "expression");
      Local.BoolValues[P] = *V;
      continue;
    }
    auto PV = pointerBase(A, Env);
    if (!PV)
      return error(E, "unsupported helper argument: expected a pointer "
                      "argument");
    if (Kind->DType != PV->DType ||
        !(Kind->Form == PV->Form ||
          (Kind->Form == Param::Input && PV->Form == Param::Buffer)))
      return error(E, "unsupported helper argument: pointer parameter does "
                      "not match the caller argument");
    Local.Pointers[P] = PointerValue{PV->SSA, PV->DType, Kind->Form};
  }
  Stack.push_back(Def);
  bool OK = stmt(Body, Local);
  Stack.pop_back();
  if (OK)
    Env.merge(Local, Local);
  return OK;
}
} // namespace pto_frontend
