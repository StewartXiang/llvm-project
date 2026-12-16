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
          if (Op.Arity != (Op.Form == Operation::Unary ? 2u : 3u))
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

static bool writable_target(const Expr *E) {
  auto *P = dyn_cast_or_null<ParmVarDecl>(reference(E));
  return !P || !P->getType().getNonReferenceType().isConstQualified();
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
  switch (Op->Form) {
  case Operation::Load:
  case Operation::Store:
    return transfer(E, *Op, Env);
  case Operation::Unary:
  case Operation::Binary:
    return elementwise(E, *Op, Env);
  }
  return error(E, "unsupported operation");
}

bool Lowering::transfer(const CallExpr *E, const Operation &Op, Scope &Env) {
  bool Store = Op.Form == Operation::Store;
  if (!Env.Index || reference(E->getArg(2)) != Env.Index)
    return error(E, "unsupported block index: use the current loop variable");
  auto T = Env.lookup(E->getArg(Store ? 1 : 0));
  auto Base = argument(E->getArg(Store ? 0 : 1));
  if (!T || !Base ||
      (Args[*Base].Form != Param::Buffer &&
       (Store || Args[*Base].Form != Param::Input)))
    return error(
        E, "unsupported transfer: expected tile and compatible GM pointer");
  if (Args[*Base].DType != T->Type.DType)
    return error(E, "GM and tile dtype mismatch");
  if (!Store && !writable_target(E->getArg(0)))
    return error(E, "cannot load into a const tile reference");
  if (Store) {
    if (!Env.Initialized.count(T->Id))
      return error(E, "uninitialized tile in store");
    HasStore = true;
  } else {
    Env.Initialized.insert(T->Id);
  }
  IR.transfer(Op.Mnemonic, Store, *T, *Base);
  return true;
}

bool Lowering::elementwise(const CallExpr *E, const Operation &Op, Scope &Env) {
  auto D = Env.lookup(E->getArg(0));
  if (!D)
    return error(E, "expected tile destination");
  if (!writable_target(E->getArg(0)))
    return error(E, "cannot write through a const tile destination");
  std::vector<Tile> Inputs;
  for (unsigned I = 1; I < Op.Arity; ++I) {
    auto T = Env.lookup(E->getArg(I));
    if (!T || !(D->Type == T->Type))
      return error(E, "expected matching tile types");
    if (!Env.Initialized.count(T->Id))
      return error(E, "uninitialized tile in elementwise operation");
    Inputs.push_back(*T);
  }
  IR.elementwise(Op.Mnemonic, *D, Inputs);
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
    auto T = Env.lookup(E->getArg(I));
    if (!T || !P->getType()->isLValueReferenceType() ||
        P->getType().getNonReferenceType().isVolatileQualified())
      return error(
          E, "unsupported call: helper arguments must be tile references");
    Local.Tiles[P] = *T;
  }
  Stack.push_back(Def);
  bool OK = stmt(Body, Local);
  Stack.pop_back();
  if (OK)
    Env.merge(Local, Local);
  return OK;
}
} // namespace pto_frontend
