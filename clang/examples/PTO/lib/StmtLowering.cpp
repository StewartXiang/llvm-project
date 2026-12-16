// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "Lowering.h"
#include <algorithm>

namespace pto_frontend {
static bool checkCleanup(ASTContext &C, const VarDecl *V) {
  if (auto *A = V->getAttr<CleanupAttr>())
    return diagnose(C, A->getLocation(), "unsupported cleanup attribute");
  return true;
}

bool Lowering::decl(const DeclStmt *D, Scope &Env) {
  for (auto *Item : D->decls()) {
    if (auto *Alias = dyn_cast<TypeAliasDecl>(Item)) {
      // Even a pointer-to-VLA alias can evaluate a bound at runtime.
      if (Alias->getUnderlyingType()->isVariablyModifiedType())
        return diagnose(C, Alias->getLocation(),
                        "unsupported variably modified type alias");
      continue;
    }
    if (isa<StaticAssertDecl>(Item))
      continue;
    auto *V = dyn_cast<VarDecl>(Item);
    if (!V)
      return error(D, "unsupported declaration");
    if (!checkCleanup(C, V))
      return false;
    auto T = V->getType();
    if (V->isConstexpr() && T->isIntegerType() && !T.isVolatileQualified() &&
        V->getInit() && !V->getInit()->HasSideEffects(C))
      continue;
    auto S = tileShape(C, T);
    auto *Init = dyn_cast_or_null<CXXConstructExpr>(V->getInit());
    if (!S || T.hasQualifiers() || !V->hasLocalStorage() || !Init ||
        Init->getNumArgs() || !Init->getConstructor()->isTrivial())
      return diagnose(
          C, V->getLocation(),
          "unsupported declaration: expected local row-major f32/f16 VecTile");
    if (RowMode) {
      if (S->RowScalar)
        return error(D, "row reductions require full tiles");
      if (Env.Index || !Stack.empty() || RowLoopUsed ||
          (RowStep && RowStep != S->Rows))
        return error(
            D, "row mode requires same-height tiles declared before the loop");
      RowStep = S->Rows;
      S->DynamicRows = true;
    }
    Env.Tiles[V] = IR.allocate(*S);
  }
  return true;
}

bool Lowering::loop(const ForStmt *L, Scope &Env) {
  auto *Init = dyn_cast_or_null<DeclStmt>(L->getInit());
  auto *Test = dyn_cast_or_null<BinaryOperator>(L->getCond());
  auto *Inc = dyn_cast_or_null<UnaryOperator>(L->getInc());
  auto *Add = dyn_cast_or_null<CompoundAssignOperator>(L->getInc());
  auto *I = Init && Init->isSingleDecl()
                ? dyn_cast<VarDecl>(Init->getSingleDecl())
                : nullptr;
  if (I && !checkCleanup(C, I))
    return false;
  auto *Zero =
      I && I->getInit()
          ? dyn_cast<IntegerLiteral>(I->getInit()->IgnoreParenImpCasts())
          : nullptr;
  if (!Zero || !Zero->getValue().isZero() || !I->hasLocalStorage() ||
      !C.hasSameType(I->getType(), C.LongTy) || !Test ||
      Test->getOpcode() != BO_LT || reference(Test->getLHS()) != I ||
      argument(Test->getRHS()) != Count)
    return error(L,
                 "unsupported loop: expected for (long i = 0; i < count; ++i)");
  if (RowMode) {
    // Row mode uses a physical row offset, not a block number.
    auto *Step =
        Add ? dyn_cast<IntegerLiteral>(Add->getRHS()->IgnoreParenImpCasts())
            : nullptr;
    if (Env.Index || RowLoopUsed || RowStep <= 0 || !Step ||
        Add->getOpcode() != BO_AddAssign || reference(Add->getLHS()) != I ||
        Step->getValue() != static_cast<unsigned>(RowStep))
      return error(L, "unsupported row loop step: expected row += tile height");
  } else if (!Inc || !Inc->isIncrementOp() || reference(Inc->getSubExpr()) != I)
    return error(L, "unsupported loop step: use ++i");
  // No propagation out of a possibly zero-trip loop. The body must also
  // be valid on the first iteration, without relying on a prior store.
  Scope Local = Env;
  Local.Index = I;
  std::vector<Tile> ScopeTiles;
  if (RowMode) {
    for (const auto &Entry : Env.Tiles)
      ScopeTiles.push_back(Entry.second);
    std::sort(ScopeTiles.begin(), ScopeTiles.end(),
              [](Tile A, Tile B) { return A.Id < B.Id; });
  }
  IR.beginFor(RowMode ? RowStep : 0, ScopeTiles);
  if (RowMode)
    RowLoopUsed = true; // Only one row loop per kernel.
  if (!stmt(L->getBody(), Local))
    return false;
  IR.endFor();
  return true;
}

bool Lowering::branch(const IfStmt *If, Scope &Env) {
  if (RowMode && !Env.Index && !If->isConstexpr())
    return error(If, "row mode only supports runtime branches inside the loop");
  if (If->getInit() || If->getConditionVariable() || If->isConsteval())
    return error(If, "unsupported conditional initializer or consteval branch");
  if (If->isConstexpr()) {
    auto Selected = If->getNondiscardedCase(C);
    if (!Selected)
      return error(If, "unresolved constexpr condition");
    if (!*Selected)
      return true;
    Scope Local = Env;
    int SavedStep = RowStep;
    bool Ok = stmt(*Selected, Local);
    RowStep = SavedStep;
    if (Ok)
      Env.merge(Local, Local);
    return Ok;
  }
  auto P = argument(If->getCond());
  if (!P || Args[*P].Form != Param::Predicate)
    return error(If, "unsupported condition: expected a bool kernel parameter");
  Scope Then = Env, Else = Env;
  IR.beginIf(*P);
  if (!stmt(If->getThen(), Then))
    return false;
  if (If->getElse()) {
    IR.otherwise();
    if (!stmt(If->getElse(), Else))
      return false;
  }
  IR.endRegion();
  Env.merge(Then, Else);
  return true;
}

bool Lowering::stmt(const Stmt *S, Scope &Env) {
  if (auto *Body = dyn_cast<CompoundStmt>(S)) {
    int SavedStep = RowStep;
    Scope Local = Env;
    for (auto *Child : Body->body())
      if (!stmt(Child, Local))
        return false;
    RowStep = SavedStep;
    Env.merge(Local, Local);
    return true;
  }
  if (auto *D = dyn_cast<DeclStmt>(S))
    return decl(D, Env);
  if (auto *L = dyn_cast<ForStmt>(S))
    return loop(L, Env);
  if (auto *If = dyn_cast<IfStmt>(S))
    return branch(If, Env);
  if (auto *Call = dyn_cast<CallExpr>(S))
    return call(Call, Env);
  if (isa<NullStmt>(S))
    return true;
  return error(S, "unsupported statement in PTO kernel");
}
} // namespace pto_frontend
