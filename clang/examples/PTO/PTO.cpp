// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// A deliberately small, fail-closed Clang AST -> PTO text example.
#include "clang/AST/ASTConsumer.h"
#include "clang/AST/ASTContext.h"
#include "clang/AST/Attr.h"
#include "clang/AST/DeclTemplate.h"
#include "clang/AST/ExprCXX.h"
#include "clang/Frontend/CompilerInstance.h"
#include "clang/Frontend/FrontendPluginRegistry.h"
#include "llvm/ADT/DenseMap.h"
#include "llvm/Support/raw_ostream.h"
using namespace clang;
namespace {
using Bindings = llvm::DenseMap<const ValueDecl *, std::string>;

bool marked(const FunctionDecl *F, llvm::StringRef Name) {
  for (auto *A : F->specific_attrs<AnnotateAttr>())
    if (A->getAnnotation() == Name)
      return true;
  return false;
}

const ValueDecl *ref(const Expr *E) {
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

class Emitter {
  ASTContext &C;
  const FunctionDecl *Kernel;
  const VarDecl *IV = nullptr;
  const ValueDecl *Inputs[2] = {};
  Bindings Tiles;
  QualType Type;
  int Rows = 0, Cols = 0;
  std::string Text;
  llvm::raw_string_ostream OS{Text};
  unsigned Loads = 0, Adds = 0, Stores = 0;
  std::string Result;

  bool fail(SourceLocation Loc, llvm::StringRef What) {
    auto &D = C.getDiagnostics();
    D.Report(Loc, D.getCustomDiagID(DiagnosticsEngine::Error,
                                    "unsupported %0 in PTO vector example"))
        << What;
    return false;
  }

  bool declare(const VarDecl *V) {
    auto T = V->getType();
    auto *S = dyn_cast_or_null<ClassTemplateSpecializationDecl>(
        T->getAsCXXRecordDecl());
    auto *Init = dyn_cast_or_null<CXXConstructExpr>(V->getInit());
    if (!S ||
        S->getSpecializedTemplate()->getQualifiedNameAsString() !=
            "pto::VecTile" ||
        !V->hasLocalStorage() || T.hasQualifiers() || !Init ||
        Init->getNumArgs() || !Init->getConstructor()->isTrivial() ||
        !S->hasTrivialDestructor() ||
        (!Type.isNull() && !C.hasSameType(Type, T)))
      return false;
    auto A = S->getTemplateArgs().asArray();
    if (A.size() != 3 || A[0].getKind() != TemplateArgument::Type ||
        !C.hasSameType(A[0].getAsType(), C.FloatTy) ||
        A[1].getKind() != TemplateArgument::Integral ||
        A[2].getKind() != TemplateArgument::Integral)
      return false;
    Type = T;
    Rows = A[1].getAsIntegral().getSExtValue();
    Cols = A[2].getAsIntegral().getSExtValue();
    if (Tiles.size() >= 3)
      return false;
    static const char *const Names[] = {"%x", "%y", "%out"};
    auto Handle = Names[Tiles.size()];
    Tiles[V] = Handle;
    return Rows > 0 && Cols > 0 && V->getIdentifier();
  }

  bool loop(const ForStmt *L) {
    auto *Init = dyn_cast_or_null<DeclStmt>(L->getInit());
    auto *Test = dyn_cast_or_null<BinaryOperator>(L->getCond());
    auto *Inc = dyn_cast_or_null<UnaryOperator>(L->getInc());
    if (!Init || !Init->isSingleDecl() || !Test || !Inc)
      return false;
    IV = dyn_cast<VarDecl>(Init->getSingleDecl());
    if (!IV || !IV->hasLocalStorage() ||
        !C.hasSameType(IV->getType(), C.LongTy) || !IV->getInit())
      return false;
    auto *Zero = dyn_cast<IntegerLiteral>(IV->getInit()->IgnoreParenImpCasts());
    return Zero && Zero->getValue().isZero() && Test->getOpcode() == BO_LT &&
           ref(Test->getLHS()) == IV &&
           ref(Test->getRHS()) == Kernel->getParamDecl(3) &&
           Inc->isIncrementOp() && ref(Inc->getSubExpr()) == IV;
  }

  // Only transparent braces and selected compile-time branches may wrap a
  // single operation. In particular, never discard an if initializer.
  const Stmt *single(const Stmt *S) const {
    while (S) {
      if (auto *B = dyn_cast<CompoundStmt>(S)) {
        if (B->size() != 1)
          return nullptr;
        S = *B->body_begin();
        continue;
      }
      auto *If = dyn_cast<IfStmt>(S);
      if (!If || !If->isConstexpr())
        return S;
      if (If->getInit() || If->getConditionVariable())
        return nullptr;
      auto Selected = If->getNondiscardedCase(C);
      if (!Selected)
        return nullptr;
      S = *Selected;
    }
    return nullptr;
  }

  // A helper is a single reference-only forwarding expression. Bind its
  // parameters to existing SSA handles, never to fresh allocations.
  bool add(const CallExpr *Call, const Bindings &Env, bool Nested = false) {
    auto *F = Call->getDirectCallee();
    if (!F || Call->getNumArgs() != 3 || F->getNumParams() != 3 ||
        !F->getReturnType()->isVoidType())
      return false;
    std::string Arg[3];
    for (unsigned I = 0; I < 3; ++I) {
      auto *D = ref(Call->getArg(I));
      if (!D || !Env.count(D))
        return false;
      Arg[I] = Env.lookup(D);
    }
    if (marked(F, "pto.add") &&
        F->getQualifiedNameAsString() == "pto::add_into") {
      if (Loads != 2 || Adds || Stores || Arg[0] != Result ||
          Arg[1] == Result || Arg[2] == Result)
        return false;
      OS << "      pto.tadd ins(" << Arg[1] << ", " << Arg[2]
         << " : !V, !V) outs(" << Arg[0] << " : !V)\n";
      ++Adds;
      return true;
    }
    if (Nested || F->isVariadic())
      return false;
    auto *Body = dyn_cast_or_null<CompoundStmt>(F->getBody());
    if (!Body || Body->size() != 1)
      return false;
    Bindings Local;
    for (unsigned I = 0; I < 3; ++I) {
      auto *P = F->getParamDecl(I);
      if (!P->getType()->isLValueReferenceType() ||
          !C.hasSameUnqualifiedType(P->getType().getNonReferenceType(), Type))
        return false;
      Local[P] = Arg[I];
    }
    auto *Inner = dyn_cast_or_null<CallExpr>(single(Body));
    return Inner && add(Inner, Local, true);
  }

  bool statement(const Stmt *S) {
    S = single(S);
    if (!S) return false;
    auto *Guard = dyn_cast<IfStmt>(S);
    if (Guard) {
      if (Kernel->getNumParams() != 5 || Guard->getInit() ||
          Guard->getConditionVariable() || Guard->getElse() ||
          ref(Guard->getCond()) != Kernel->getParamDecl(4))
        return false;
      S = single(Guard->getThen());
    }
    auto *Call = dyn_cast_or_null<CallExpr>(S);
    if (!Call || !Call->getDirectCallee() || Call->getNumArgs() != 3)
      return false;
    auto *F = Call->getDirectCallee();
    bool Store =
        marked(F, "pto.store") && F->getQualifiedNameAsString() == "pto::store";
    bool Load =
        marked(F, "pto.load") && F->getQualifiedNameAsString() == "pto::load";
    if (Guard && !Store)
      return false;
    if (!Load && !Store)
      return add(Call, Tiles);
    if (Stores || (Store ? Adds != 1 : Loads >= 2) ||
        ref(Call->getArg(2)) != IV)
      return false;
    auto *T = ref(Call->getArg(Store ? 1 : 0));
    auto *Base = ref(Call->getArg(Store ? 0 : 1));
    if (!T || !Tiles.count(T) || !Base)
      return false;
    auto Name = Tiles.lookup(T);
    unsigned Index = 2;
    if (Store) {
      if (Name != Result || Base != Kernel->getParamDecl(2))
        return false;
      ++Stores;
    } else {
      // Match the pointer declaration, not the order of the two loads.
      Index = Base == Kernel->getParamDecl(0) ? 0 : 1;
      if (Base != Kernel->getParamDecl(Index) || Inputs[Index] ||
          Inputs[1 - Index] == T)
        return false;
      Inputs[Index] = T;
      if (++Loads == 2)
        for (const auto &E : Tiles)
          if (E.first != Inputs[0] && E.first != Inputs[1])
            Result = E.second;
    }
    const char *Parts[] = {"%pa", "%pb", "%pc"};
    const char *Views[] = {"%A", "%B", "%C"};
    auto Part = Parts[Index];
    auto View = Views[Index];
    OS << "      " << Part << " = pto.partition_view " << View
       << ", offsets = [%off, %z], sizes = [%rows, %cols] : !G -> !P\n";
    if (Guard)
      OS << "      scf.if %write {\n  ";
    if (Store)
      OS << "      pto.tstore ins(" << Name << " : !V) outs(" << Part
         << " : !P)\n";
    else
      OS << "      pto.tload ins(" << Part << " : !P) outs(" << Name
         << " : !V)\n";
    if (Guard)
      OS << "      }\n";
    return true;
  }


public:
  Emitter(ASTContext &C, const FunctionDecl *K) : C(C), Kernel(K) {}
  void run() {
    auto *K = Kernel;
    auto *Body = dyn_cast_or_null<CompoundStmt>(K->getBody());
    QualType Params[] = {C.getPointerType(C.FloatTy.withConst()),
                         C.getPointerType(C.FloatTy.withConst()),
                         C.getPointerType(C.FloatTy), C.LongTy, C.BoolTy};
    if (!Body || K->isVariadic() ||
        K->getNameAsString().find_first_not_of(
            "_abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ012345678"
            "9") != std::string::npos ||
        !K->getIdentifier() || !K->getReturnType()->isVoidType() ||
        K->getNumParams() < 4 || K->getNumParams() > 5 ||
        C.getTypeSize(C.LongTy) != 64) {
      fail(K->getLocation(), "kernel signature");
      return;
    }
    for (unsigned I = 0; I < K->getNumParams(); ++I)
      if (!C.hasSameType(K->getParamDecl(I)->getType(), Params[I])) {
        fail(K->getParamDecl(I)->getLocation(), "parameter");
        return;
      }
    const ForStmt *Loop = nullptr;
    for (auto *S : Body->body()) {
      if (!Loop && isa<ForStmt>(S)) {
        Loop = cast<ForStmt>(S);
        continue;
      }
      auto *Decl = dyn_cast<DeclStmt>(S);
      if (Loop || !Decl) {
        fail(S->getBeginLoc(), "statement");
        return;
      }
      for (auto *D : Decl->decls()) {
        if (isa<TypeAliasDecl, StaticAssertDecl>(D))
          continue;
        auto *V = dyn_cast<VarDecl>(D);
        if (V && V->isConstexpr() && V->getType()->isIntegerType() &&
            !V->getType().isVolatileQualified() && V->getInit() &&
            !V->getInit()->HasSideEffects(C))
          continue;
        if (!V || !declare(V)) {
          fail(D->getLocation(), "declaration");
          return;
        }
      }
    }
    if (Tiles.size() != 3 || !Loop || !loop(Loop) ||
        !isa<CompoundStmt>(Loop->getBody())) {
      fail(K->getLocation(), "tile declarations or loop");
      return;
    }
    OS << "!V = !pto.tile_buf<vec, " << Rows << "x" << Cols
       << "xf32>\n!G = !pto.tensor_view<?x?xf32>\n!P = "
          "!pto.partition_tensor_view<"
       << Rows << "x" << Cols << "xf32>\n";
    OS << "module attributes {pto.target_arch = \"a5\"} {\n  func.func @"
       << K->getName()
       << "(%a: !pto.ptr<f32>, %b: !pto.ptr<f32>, %c: !pto.ptr<f32>, %n: index";
    if (K->getNumParams() == 5)
      OS << ", %write: i1";
    OS << ") attributes {pto.entry, pto.kernel_kind = "
          "#pto.kernel_kind<vector>} {\n    %z = arith.constant 0 : index\n    "
          "%one = arith.constant 1 : index\n    %rows = arith.constant "
       << Rows << " : index\n    %cols = arith.constant " << Cols
       << " : index\n    %height = arith.muli %n, %rows : index\n";
    for (char Ch = 'A'; Ch <= 'C'; ++Ch)
      OS << "    %" << Ch << " = pto.make_tensor_view %" << char(Ch - 'A' + 'a')
         << ", shape = [%height, %cols], strides = [%cols, %one] : !G\n";
    for (auto *S : Body->body())
      if (auto *DS = dyn_cast<DeclStmt>(S))
        for (auto *D : DS->decls())
          if (auto *V = dyn_cast<VarDecl>(D); V && Tiles.count(V))
            OS << "    " << Tiles.lookup(V) << " = pto.alloc_tile : !V\n";
    OS << "    scf.for %i = %z to %n step %one {\n      %off = arith.muli %i, "
          "%rows : index\n";
    for (auto *S : cast<CompoundStmt>(Loop->getBody())->body())
      if (!statement(S)) {
        fail(S->getBeginLoc(), "call or operand");
        return;
      }
    if (Stores != 1) {
      fail(Loop->getBeginLoc(), "incomplete tile data flow");
      return;
    }
    OS << "    }\n    return\n  }\n}\n";
    llvm::outs() << OS.str();
  }
};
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
    Emitter(C, Entry).run();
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
FrontendPluginRegistry::Add<Action> Registration("emit-pto",
                                                 "emit vector tile PTO IR");
} // namespace
