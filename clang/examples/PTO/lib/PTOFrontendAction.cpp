// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// A deliberately small, fail-closed Clang AST -> PTO text example.
#include "Lowering.h"
#include "clang/AST/ASTConsumer.h"
#include "clang/Frontend/CompilerInstance.h"
#include "clang/Frontend/FrontendPluginRegistry.h"
using namespace clang;
using namespace pto_frontend;
namespace {
class Consumer : public ASTConsumer {
  void HandleTranslationUnit(ASTContext &C) override {
    if (C.getDiagnostics().hasErrorOccurred())
      return;
    FunctionDecl *Entry = nullptr;
    for (auto *D : C.getTranslationUnitDecl()->decls())
      if (auto *F = dyn_cast<FunctionDecl>(D))
        if (F->doesThisDeclarationHaveABody() && marked(F, "pto::kernel")) {
          if (Entry) {
            Entry = nullptr;
            break;
          }
          Entry = F;
        }
    if (!Entry) {
      auto &D = C.getDiagnostics();
      D.Report(D.getCustomDiagID(DiagnosticsEngine::Error,
                                 "expected exactly one top-level PTO kernel"));
      return;
    }
    lowerKernel(C, Entry);
  }
};
class Action : public PluginASTAction {
  std::unique_ptr<ASTConsumer> CreateASTConsumer(CompilerInstance &,
                                                 llvm::StringRef) override {
    return std::make_unique<Consumer>();
  }
  bool ParseArgs(const CompilerInstance &,
                 const std::vector<std::string> &) override {
    return true;
  }
};
FrontendPluginRegistry::Add<Action> Registration("emit-pto", "emit A5 PTO IR");
} // namespace
