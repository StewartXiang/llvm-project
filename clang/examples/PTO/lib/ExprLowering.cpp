// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "Lowering.h"
namespace pto_frontend {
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

std::optional<unsigned> Lowering::argument(const Expr *E) const {
  auto *P = dyn_cast_or_null<ParmVarDecl>(reference(E));
  if (!P || P->getDeclContext() != &Kernel)
    return std::nullopt;
  return P->getFunctionScopeIndex();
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
} // namespace pto_frontend
