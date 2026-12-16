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
#define PTO_OP(K, A, N, M) {Operation::K, A, N, M},
#include "Operations.def"
#undef PTO_OP
  };
  auto Name = F->getQualifiedNameAsString();
  for (const auto &Op : Ops)
    if (Name == Op.Name && marked(F, Op.Annotation))
      return &Op;
  return nullptr;
}

bool Lowering::call(const CallExpr *E, Scope &Env) {
  auto *F = E->getDirectCallee();
  if (!F || isa<CXXMethodDecl>(F) || F->isVariadic() ||
      !F->getReturnType()->isVoidType() || E->getNumArgs() != F->getNumParams())
    return error(E, "unsupported call: expected a direct void function");
  auto *Op = resolve(F);
  if (!Op)
    return helper(E, F, Env);
  if (E->getNumArgs() != 3)
    return error(E, "unsupported primitive signature");
  switch (Op->Form) {
  case Operation::Load:
  case Operation::Store:
    return transfer(E, Op->Form == Operation::Store, Env);
  case Operation::Binary:
    return binary(E, *Op, Env);
  }
  return error(E, "unsupported operation");
}

bool Lowering::transfer(const CallExpr *E, bool Store, Scope &Env) {
  if (!Env.Index || reference(E->getArg(2)) != Env.Index)
    return error(E, "unsupported block index: use the current loop variable");
  auto T = Env.lookup(E->getArg(Store ? 1 : 0));
  auto Base = argument(E->getArg(Store ? 0 : 1));
  if (!T || !Base ||
      (Args[*Base] != Param::Buffer && (Store || Args[*Base] != Param::Input)))
    return error(
        E, "unsupported transfer: expected tile and compatible GM pointer");
  if (Store) {
    if (!Env.Initialized.count(T->Id))
      return error(E, "uninitialized tile in store");
    IR.store(*Base, *T);
    HasStore = true;
  } else {
    IR.load(*T, *Base);
    Env.Initialized.insert(T->Id);
  }
  return true;
}

bool Lowering::binary(const CallExpr *E, const Operation &Op, Scope &Env) {
  auto D = Env.lookup(E->getArg(0)), A = Env.lookup(E->getArg(1)),
       B = Env.lookup(E->getArg(2));
  if (!D || !A || !B || !(D->Size == A->Size && D->Size == B->Size))
    return error(E, "expected three same-shape tile handles");
  if (!Env.Initialized.count(A->Id) || !Env.Initialized.count(B->Id))
    return error(E, "uninitialized tile in binary operation");
  IR.binary(Op.Mnemonic, *D, *A, *B);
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
