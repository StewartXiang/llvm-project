// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "Lowering.h"
#include <limits>
namespace pto_frontend {
static std::optional<long long> intConstValue(const Expr *E, ASTContext &C) {
  auto V = E->getIntegerConstantExpr(C);
  if (!V || V->getBitWidth() > 64)
    return std::nullopt;
  if (V->isSigned())
    return V->getSExtValue();
  auto U = V->getZExtValue();
  if (U > static_cast<uint64_t>(std::numeric_limits<long long>::max()))
    return std::nullopt;
  return static_cast<long long>(U);
}
const ValueDecl *reference(const Expr *E) {
  if (!E)
    return nullptr;
  E = E->IgnoreParens();
  while (auto *Cast = dyn_cast<ImplicitCastExpr>(E)) {
    if (Cast->getCastKind() != CK_NoOp &&
        Cast->getCastKind() != CK_LValueToRValue)
      return nullptr;
    E = Cast->getSubExpr()->IgnoreParens();
  }
  if (auto *R = dyn_cast<DeclRefExpr>(E))
    return R->getDecl();
  return nullptr;
}

std::optional<unsigned> Lowering::argument(const Expr *E,
                                           const Scope &Env) const {
  auto *D = reference(E);
  if (!D)
    return std::nullopt;
  if (auto *P = dyn_cast<ParmVarDecl>(D))
    if (P->getDeclContext() == &Kernel)
      return P->getFunctionScopeIndex();
  auto It = Env.ArgAliases.find(D);
  if (It != Env.ArgAliases.end())
    return It->second;
  return std::nullopt;
}
std::optional<Tile> Scope::lookup(const Expr *E) const {
  auto *D = reference(E);
  if (D && Tiles.count(D))
    return Tiles.lookup(D);
  return std::nullopt;
}
void Scope::merge(const Scope &Then, const Scope &Else) {
  for (const auto &Binding : Tiles) {
    unsigned Id = Binding.second.Id;
    if (Then.Initialized.count(Id) && Else.Initialized.count(Id))
      Initialized.insert(Id);
  }
}

std::optional<std::string> Lowering::indexValue(const Expr *E, Scope &Env) {
  E = E->IgnoreParens();
  if (auto V = intConstValue(E, C))
    return IR.indexConstant(*V);
  if (auto *B = dyn_cast<BinaryOperator>(E)) {
    if (B->getOpcode() == BO_Div || B->getOpcode() == BO_Rem) {
      auto D = intConstValue(B->getRHS(), C);
      if (!D || *D == 0 || *D == -1)
        return std::nullopt;
    }
    const char *Op = nullptr;
    switch (B->getOpcode()) {
    case BO_Add:
      Op = "addi";
      break;
    case BO_Sub:
      Op = "subi";
      break;
    case BO_Mul:
      Op = "muli";
      break;
    case BO_Rem:
      Op = B->getType()->isUnsignedIntegerType() ? "remui" : "remsi";
      break;
    case BO_Div:
      Op = B->getType()->isUnsignedIntegerType() ? "divui" : "divsi";
      break;
    default:
      return std::nullopt;
    }
    auto L = indexValue(B->getLHS(), Env), R = indexValue(B->getRHS(), Env);
    if (!L || !R)
      return std::nullopt;
    return IR.arith(Op, *L, *R);
  }
  if (auto *C = dyn_cast<ConditionalOperator>(E)) {
    auto Cond = condition(C->getCond(), Env);
    auto T = indexValue(C->getTrueExpr(), Env);
    auto F = indexValue(C->getFalseExpr(), Env);
    if (!Cond || !T || !F)
      return std::nullopt;
    return IR.select(*Cond, *T, *F, "index");
  }
  auto *D = reference(E);
  if (!D)
    return std::nullopt;
  auto Alias = Env.IndexValues.find(D);
  if (Alias != Env.IndexValues.end())
    return Alias->second;
  if (D == Env.Index)
    return IR.loopIndex();
  auto Arg = argument(E, Env);
  if (Arg &&
      (Args[*Arg].Form == Param::Count || Args[*Arg].Form == Param::Scalar))
    return IR.argValue(*Arg);
  return std::nullopt;
}

std::optional<std::string> Lowering::condition(const Expr *E, Scope &Env) {
  E = E->IgnoreParens();
  if (auto *Cast = dyn_cast<ImplicitCastExpr>(E)) {
    auto K = Cast->getCastKind();
    if (K == CK_NoOp || K == CK_LValueToRValue)
      return condition(Cast->getSubExpr(), Env);
    return std::nullopt;
  }
  if (auto *U = dyn_cast<UnaryOperator>(E)) {
    if (U->getOpcode() != UO_LNot)
      return std::nullopt;
    auto V = condition(U->getSubExpr(), Env);
    if (!V)
      return std::nullopt;
    return IR.boolNot(*V);
  }
  if (auto *B = dyn_cast<BinaryOperator>(E)) {
    if (B->getOpcode() == BO_LAnd || B->getOpcode() == BO_LOr) {
      auto L = condition(B->getLHS(), Env), R = condition(B->getRHS(), Env);
      if (!L || !R)
        return std::nullopt;
      return B->getOpcode() == BO_LAnd ? IR.boolAnd(*L, *R) : IR.boolOr(*L, *R);
    }
    if (B->getOpcode() == BO_EQ || B->getOpcode() == BO_NE) {
      auto BoolOperand = [&](const Expr *X) -> std::optional<std::string> {
        X = X->IgnoreParens();
        if (auto *Cast = dyn_cast<ImplicitCastExpr>(X))
          if (Cast->getCastKind() == CK_IntegralCast &&
              Cast->getSubExpr()->getType()->isBooleanType() &&
              Cast->getType()->isIntegerType())
            X = Cast->getSubExpr();
        return condition(X, Env);
      };
      auto L = BoolOperand(B->getLHS());
      if (L) {
        auto R = BoolOperand(B->getRHS());
        if (R) {
          auto X = IR.boolXor(*L, *R);
          return B->getOpcode() == BO_EQ ? IR.boolNot(X) : X;
        }
      }
    }
    const bool Unsigned = B->getLHS()->getType()->isUnsignedIntegerType();
    const char *Pred = nullptr;
    switch (B->getOpcode()) {
    case BO_EQ:
      Pred = "eq";
      break;
    case BO_NE:
      Pred = "ne";
      break;
    case BO_LT:
      Pred = Unsigned ? "ult" : "slt";
      break;
    case BO_LE:
      Pred = Unsigned ? "ule" : "sle";
      break;
    case BO_GT:
      Pred = Unsigned ? "ugt" : "sgt";
      break;
    case BO_GE:
      Pred = Unsigned ? "uge" : "sge";
      break;
    default:
      return std::nullopt;
    }
    auto L = indexValue(B->getLHS(), Env), R = indexValue(B->getRHS(), Env);
    if (!L || !R)
      return std::nullopt;
    return IR.compare(Pred, *L, *R);
  }
  if (auto *C = dyn_cast<ConditionalOperator>(E)) {
    auto Cond = condition(C->getCond(), Env);
    auto T = condition(C->getTrueExpr(), Env);
    auto F = condition(C->getFalseExpr(), Env);
    if (!Cond || !T || !F)
      return std::nullopt;
    return IR.select(*Cond, *T, *F, "i1");
  }
  if (auto *BL = dyn_cast<CXXBoolLiteralExpr>(E))
    return IR.boolConstant(BL->getValue());
  if (auto *D = reference(E)) {
    auto Alias = Env.BoolValues.find(D);
    if (Alias != Env.BoolValues.end())
      return Alias->second;
  }
  auto Arg = argument(E, Env);
  if (Arg && Args[*Arg].Form == Param::Predicate)
    return IR.argValue(*Arg);
  return std::nullopt;
}

std::optional<PointerValue> Lowering::pointerBase(const Expr *E,
                                                  const Scope &Env) {
  E = E->IgnoreParens();
  if (auto *D = reference(E))
    if (auto It = Env.Pointers.find(D); It != Env.Pointers.end())
      return It->second;
  if (auto *B = dyn_cast<BinaryOperator>(E)) {
    if (B->getOpcode() != BO_Add)
      return std::nullopt;
    const Expr *PtrE = nullptr, *OffE = nullptr;
    if (B->getLHS()->getType()->isPointerType()) {
      PtrE = B->getLHS();
      OffE = B->getRHS();
    } else if (B->getRHS()->getType()->isPointerType()) {
      PtrE = B->getRHS();
      OffE = B->getLHS();
    }
    if (!PtrE || !OffE)
      return std::nullopt;
    auto V = pointerBase(PtrE, Env);
    if (!V)
      return std::nullopt;
    auto Const = intConstValue(OffE, C);
    if (!Const)
      return std::nullopt;
    auto SSA = IR.pointerOffset(V->SSA, V->DType, *Const);
    return PointerValue{SSA, V->DType, V->Form};
  }
  auto Arg = argument(E, Env);
  if (!Arg)
    return std::nullopt;
  auto F = Args[*Arg].Form;
  if (F != Param::Input && F != Param::Buffer)
    return std::nullopt;
  return PointerValue{IR.argValue(*Arg), Args[*Arg].DType, F};
}
} // namespace pto_frontend
