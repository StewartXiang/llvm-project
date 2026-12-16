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
  if (C.hasSameType(T, C.LongTy))
    return Param::Count;
  if (C.hasSameType(T, C.BoolTy))
    return Param::Predicate;
  if (C.hasSameType(T, C.getPointerType(C.FloatTy)))
    return Param::Buffer;
  if (C.hasSameType(T, C.getPointerType(C.FloatTy.withConst())))
    return Param::Input;
  return std::nullopt;
}

std::optional<Shape> tileShape(ASTContext &C, QualType T) {
  auto *S = dyn_cast_or_null<ClassTemplateSpecializationDecl>(
      T->getAsCXXRecordDecl());
  if (!S ||
      S->getSpecializedTemplate()->getQualifiedNameAsString() !=
          "pto::VecTile" ||
      !S->hasTrivialDestructor() || !S->isEmpty())
    return std::nullopt;
  auto A = S->getTemplateArgs().asArray();
  if (A.size() != 3 || A[0].getKind() != TemplateArgument::Type ||
      !C.hasSameType(A[0].getAsType(), C.FloatTy) ||
      A[1].getKind() != TemplateArgument::Integral ||
      A[2].getKind() != TemplateArgument::Integral)
    return std::nullopt;
  int R = A[1].getAsIntegral().getSExtValue();
  int K = A[2].getAsIntegral().getSExtValue();
  if (R <= 0 || K <= 0)
    return std::nullopt;
  return Shape{R, K};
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
    if (!Kind || (*Kind == Param::Count && Count)) {
      diagnose(C, P->getLocation(),
               "unsupported parameter: use float pointers, bool and one long "
               "block count");
      return;
    }
    if (*Kind == Param::Count)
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
