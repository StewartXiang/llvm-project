// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "Lowering.h"
#include "llvm/Support/raw_ostream.h"

namespace pto_frontend {
bool diagnose(ASTContext &C, SourceLocation Loc, llvm::StringRef Message) {
  auto &D = C.getDiagnostics();
  D.Report(Loc, D.getCustomDiagID(DiagnosticsEngine::Error, "PTO: %0"))
      << Message;
  return false;
}

std::optional<Param> parameter(ASTContext &C, QualType T) {
  // A by-value const qualifier does not change the ABI. Volatile reads do
  // have observable effects and cannot be replaced by one SSA argument.
  if (T.isVolatileQualified())
    return std::nullopt;
  if (C.hasSameUnqualifiedType(T, C.LongTy))
    return Param{Param::Count};
  if (C.hasSameUnqualifiedType(T, C.BoolTy))
    return Param{Param::Predicate};
  for (Element E : {Element::F32, Element::F16}) {
    QualType Scalar = E == Element::F32 ? C.FloatTy : C.Float16Ty;
    if (C.hasSameUnqualifiedType(T, C.getPointerType(Scalar)))
      return Param{Param::Buffer, E};
    if (C.hasSameUnqualifiedType(T, C.getPointerType(Scalar.withConst())))
      return Param{Param::Input, E};
  }
  return std::nullopt;
}

std::optional<TileType> tileShape(ASTContext &C, QualType T) {
  auto *S = dyn_cast_or_null<ClassTemplateSpecializationDecl>(
      T->getAsCXXRecordDecl());
  if (!S || !S->hasTrivialDestructor() || !S->isEmpty())
    return std::nullopt;
  auto A = S->getTemplateArgs().asArray();
  auto Name = S->getSpecializedTemplate()->getQualifiedNameAsString();
  if (Name == "pto::RowValues" && A.size() == 1 &&
      A[0].getKind() == TemplateArgument::Integral) {
    int R = A[0].getAsIntegral().getSExtValue();
    if (R > 0)
      return TileType{R, 8, Element::F32, Layout::RowMajor, false, true};
    return std::nullopt;
  }
  if (Name != "pto::VecTile" || A.size() != 4 ||
      A[0].getKind() != TemplateArgument::Type ||
      A[3].getKind() != TemplateArgument::Integral ||
      !A[3].getAsIntegral().isZero() ||
      A[1].getKind() != TemplateArgument::Integral ||
      A[2].getKind() != TemplateArgument::Integral)
    return std::nullopt;
  int R = A[1].getAsIntegral().getSExtValue();
  int K = A[2].getAsIntegral().getSExtValue();
  if (R <= 0 || K <= 0)
    return std::nullopt;
  if (C.hasSameType(A[0].getAsType(), C.FloatTy))
    return TileType{R, K, Element::F32};
  if (C.hasSameType(A[0].getAsType(), C.Float16Ty))
    return TileType{R, K, Element::F16};
  return std::nullopt;
}

void lowerKernel(ASTContext &C, const FunctionDecl *K) {
  if (!K->getIdentifier() || K->isVariadic() ||
      !K->getReturnType()->isVoidType() || C.getTypeSize(C.LongTy) != 64 ||
      K->getNameAsString().find_first_not_of(
          "_abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789") !=
          std::string::npos) {
    diagnose(
        C, K->getLocation(),
        "unsupported kernel signature: expected void, LP64 and ASCII name");
    return;
  }
  std::vector<Param> Args;
  std::optional<unsigned> Count;
  for (auto *P : K->parameters()) {
    auto Kind = parameter(C, P->getType());
    if (!Kind || (Kind->Form == Param::Count && Count)) {
      diagnose(C, P->getLocation(),
               "unsupported parameter: use float/_Float16 pointers, bool and "
               "one long "
               "block count");
      return;
    }
    if (Kind->Form == Param::Count)
      Count = Args.size();
    Args.push_back(*Kind);
  }
  if (!Count) {
    diagnose(C, K->getLocation(), "missing long block count");
    return;
  }
  Lowering(C, *K, std::move(Args), *Count).run();
}

void Lowering::run() {
  Scope Env;
  if (!stmt(Kernel.getBody(), Env))
    return;
  if (!HasStore) {
    diagnose(C, Kernel.getLocation(), "kernel has no store");
    return;
  }
  llvm::outs() << IR.finish(Kernel.getNameAsString(), Args);
}
} // namespace pto_frontend
