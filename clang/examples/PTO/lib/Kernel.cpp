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
    if (!Kind) {
      diagnose(C, P->getLocation(),
               "unsupported parameter: use float/_Float16 pointers, bool and "
               "at least one long extent");
      return;
    }
    if (Kind->Form == Param::Count && Count)
      Kind->Form = Param::Scalar;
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
  const auto *Body = dyn_cast<CompoundStmt>(Kernel.getBody());
  if (!Body) {
    diagnose(C, Kernel.getLocation(), "unsupported kernel body");
    return;
  }
  Scope Local = Env;
  unsigned Open = 0;
  std::vector<const Stmt *> Children;
  for (const Stmt *S : Body->body())
    Children.push_back(S);
  for (unsigned I = 0; I < Children.size(); ++I) {
    const Stmt *Child = Children[I];
    if (auto *If = dyn_cast<IfStmt>(Child)) {
      if (!If->getInit() && !If->getElse() && !If->isConstexpr() &&
          !If->isConsteval() && !If->getConditionVariable()) {
        const Stmt *Then = If->getThen();
        if (auto *B = dyn_cast<CompoundStmt>(Then)) {
          std::vector<const Stmt *> Inner;
          for (const Stmt *S : B->body())
            Inner.push_back(S);
          if (Inner.size() == 1)
            Then = Inner.front();
        }
        if (auto *R = dyn_cast<ReturnStmt>(Then)) {
          if (!R->getRetValue()) {
            if (RowMode && !Local.Index) {
              error(If, "row mode only supports runtime branches inside the "
                        "loop");
              return;
            }
            auto Cond = condition(If->getCond(), Local);
            if (!Cond) {
              error(If,
                    "unsupported entry guard condition: use a bool parameter, "
                    "comparison or boolean expression");
              return;
            }
            IR.beginIf(IR.boolNot(*Cond));
            ++Open;
            continue;
          }
        }
      }
    }
    if (auto *R = dyn_cast<ReturnStmt>(Child)) {
      if (R->getRetValue() || I + 1 != Children.size()) {
        error(R, "unsupported return: only a leading top-level entry guard is "
                 "supported");
        return;
      }
      continue;
    }
    if (!stmt(Child, Local))
      return;
  }
  for (unsigned K = 0; K < Open; ++K)
    IR.endRegion();
  Env.merge(Local, Local);
  if (!HasStore) {
    diagnose(C, Kernel.getLocation(), "kernel has no store");
    return;
  }
  llvm::outs() << IR.finish(Kernel.getNameAsString(), Args);
}
} // namespace pto_frontend
