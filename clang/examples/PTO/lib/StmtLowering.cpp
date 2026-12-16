// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "Lowering.h"
#include <algorithm>

namespace pto_frontend {
static bool checkCleanup(ASTContext &C, const VarDecl *V) {
  if (auto *A = V->getAttr<CleanupAttr>())
    return diagnose(C, A->getLocation(), "unsupported cleanup attribute");
  return true;
}

static const IfStmt *continueGuard(const Stmt *S) {
  auto *If = dyn_cast<IfStmt>(S);
  if (!If || If->getInit() || If->getElse() || If->isConstexpr() ||
      If->isConsteval() || If->getConditionVariable())
    return nullptr;
  const Stmt *Then = If->getThen();
  if (auto *B = dyn_cast<CompoundStmt>(Then)) {
    std::vector<const Stmt *> Inner;
    for (const Stmt *C : B->body())
      Inner.push_back(C);
    if (Inner.size() != 1)
      return nullptr;
    Then = Inner.front();
  }
  return isa<ContinueStmt>(Then) ? If : nullptr;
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
    if (!T.isVolatileQualified() && V->hasLocalStorage() && V->getInit()) {
      QualType U = T.getUnqualifiedType();
      if (C.hasSameType(U, C.LongTy) || C.hasSameType(U, C.BoolTy)) {
        auto Idx = argument(V->getInit(), Env);
        auto Want =
            C.hasSameType(U, C.LongTy) ? Param::Count : Param::Predicate;
        if (Idx && Args[*Idx].Form == Want) {
          Env.ArgAliases[V] = *Idx;
          continue;
        }
        if (C.hasSameType(U, C.LongTy)) {
          if (auto Val = indexValue(V->getInit(), Env)) {
            Env.IndexValues[V] = *Val;
            continue;
          }
        } else {
          if (auto Val = condition(V->getInit(), Env)) {
            Env.BoolValues[V] = *Val;
            continue;
          }
        }
        return diagnose(C, V->getLocation(),
                        "unsupported scalar declaration: expected a matching "
                        "kernel parameter alias");
      }
      if (T->isReferenceType()) {
        QualType Base = T.getNonReferenceType();
        auto S = tileShape(C, Base.getUnqualifiedType());
        if (S) {
          if (Base.isVolatileQualified())
            return diagnose(C, V->getLocation(),
                            "unsupported volatile tile reference");
          if (RowMode && S->RowScalar)
            return error(D, "row reductions require full tiles");
          auto TileVal = Env.lookup(V->getInit());
          if (!TileVal)
            return diagnose(
                C, V->getLocation(),
                "unsupported tile alias: expected an existing tile");
          Env.Tiles[V] = *TileVal;
          if (Base.isConstQualified())
            Env.ReadOnly.insert(V);
          continue;
        }
      }
    }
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
  if (!I || !I->getInit() || !I->hasLocalStorage() ||
      !C.hasSameType(I->getType(), C.LongTy) || !Test ||
      Test->getOpcode() != BO_LT || reference(Test->getLHS()) != I)
    return error(L,
                 "unsupported loop: expected for (long i = 0; i < count; ++i)");
  std::string Start, End;
  if (RowMode) {
    // Row mode uses a physical row offset, not a block number.
    auto *Zero = dyn_cast<IntegerLiteral>(I->getInit()->IgnoreParenImpCasts());
    auto *Step =
        Add ? dyn_cast<IntegerLiteral>(Add->getRHS()->IgnoreParenImpCasts())
            : nullptr;
    if (!Zero || !Zero->getValue().isZero() || Env.Index || RowLoopUsed ||
        RowStep <= 0 || !Step || Add->getOpcode() != BO_AddAssign ||
        reference(Add->getLHS()) != I ||
        Step->getValue() != static_cast<unsigned>(RowStep) ||
        argument(Test->getRHS(), Env) != Count)
      return error(L, "unsupported row loop step: expected row += tile height");
    Start = IR.indexConstant(0);
    End = IR.argValue(Count);
  } else {
    if (!Inc || !Inc->isIncrementOp() || reference(Inc->getSubExpr()) != I)
      return error(L, "unsupported loop step: use ++i");
    auto S = indexValue(I->getInit(), Env);
    auto E = indexValue(Test->getRHS(), Env);
    if (!S || !E)
      return error(
          L, "unsupported loop: expected for (long i = start; i < end; ++i)");
    Start = *S;
    End = *E;
  }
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
    ScopeTiles.erase(std::unique(ScopeTiles.begin(), ScopeTiles.end(),
                                 [](Tile A, Tile B) { return A.Id == B.Id; }),
                     ScopeTiles.end());
  }
  IR.beginFor(RowMode ? RowStep : 0, ScopeTiles, Start, End);
  if (RowMode)
    RowLoopUsed = true; // Only one row loop per kernel.
  if (RowMode) {
    if (!stmt(L->getBody(), Local))
      return false;
  } else if (auto *Body = dyn_cast<CompoundStmt>(L->getBody())) {
    Scope BodyScope = Local;
    unsigned Open = 0;
    std::vector<const Stmt *> Children;
    for (const Stmt *Child : Body->body())
      Children.push_back(Child);
    for (size_t J = 0; J < Children.size(); ++J) {
      const Stmt *Child = Children[J];
      if (auto *If = continueGuard(Child)) {
        if (J + 1 == Children.size())
          continue;
        auto Cond = condition(If->getCond(), BodyScope);
        if (!Cond)
          return error(If,
                       "unsupported continue guard condition: expected "
                       "a bool parameter, comparison or boolean expression");
        IR.beginIf(IR.boolNot(*Cond));
        ++Open;
        continue;
      }
      if (!stmt(Child, BodyScope))
        return false;
    }
    for (unsigned K = 0; K < Open; ++K)
      IR.endRegion();
  } else if (!stmt(L->getBody(), Local)) {
    return false;
  }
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
  auto Cond = condition(If->getCond(), Env);
  if (!Cond)
    return error(If, "unsupported condition: expected a bool parameter, "
                     "comparison or boolean expression");
  Scope Then = Env, Else = Env;
  IR.beginIf(*Cond);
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
  if (isa<ReturnStmt>(S))
    return error(S, "unsupported return: only a leading top-level entry guard "
                    "is supported");
  return error(S, "unsupported statement in PTO kernel");
}
} // namespace pto_frontend
