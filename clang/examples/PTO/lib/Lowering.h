// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once
#include "PTOIRBuilder.h"
#include "clang/AST/ASTContext.h"
#include "clang/AST/Attr.h"
#include "clang/AST/DeclTemplate.h"
#include "clang/AST/ExprCXX.h"
#include "llvm/ADT/DenseMap.h"
#include <optional>

namespace pto_frontend {
using namespace clang;
bool marked(const FunctionDecl *, llvm::StringRef);
const ValueDecl *reference(const Expr *);
std::optional<TileType> tileShape(ASTContext &, QualType);
std::optional<Param> parameter(ASTContext &, QualType);
bool diagnose(ASTContext &, SourceLocation, llvm::StringRef);
void lowerKernel(ASTContext &, const FunctionDecl *);

// Lexical bindings use declaration identity. Copies at region boundaries share
// the builder, but only definitely initialized handles survive control joins.
struct Scope {
  llvm::DenseMap<const ValueDecl *, Tile> Tiles;
  std::set<unsigned> Initialized;
  const VarDecl *Index = nullptr;
  std::optional<Tile> lookup(const Expr *) const;
  void merge(const Scope &Then, const Scope &Else);
};

struct Operation {
  enum Kind { Load, Store, Unary, Binary, Reduce, Broadcast } Form;
  unsigned Arity;
  const char *Annotation;
  const char *Name;
  const char *Mnemonic;
};
const Operation *resolve(const FunctionDecl *);

class Lowering {
  ASTContext &C;
  const FunctionDecl &Kernel;
  std::vector<Param> Args;
  unsigned Count;
  bool RowMode;
  int RowStep = 0;
  bool RowLoopUsed = false;
  Builder IR;
  std::vector<const FunctionDecl *> Stack;
  bool HasStore = false;
  bool stmt(const Stmt *, Scope &);
  bool decl(const DeclStmt *, Scope &);
  bool loop(const ForStmt *, Scope &);
  bool branch(const IfStmt *, Scope &);
  bool call(const CallExpr *, Scope &);
  bool helper(const CallExpr *, const FunctionDecl *, Scope &);
  bool transfer(const CallExpr *, const Operation &, Scope &);
  bool compute(const CallExpr *, const Operation &, Scope &);
  bool error(const Stmt *S, llvm::StringRef Msg) {
    return diagnose(C, S->getBeginLoc(), Msg);
  }
  std::optional<unsigned> argument(const Expr *E) const;

public:
  Lowering(ASTContext &C, const FunctionDecl &K, std::vector<Param> Args,
           unsigned Count)
      : C(C), Kernel(K), Args(std::move(Args)), Count(Count),
        RowMode(marked(&K, "pto::rows")), IR(Count) {}
  void run();
};
} // namespace pto_frontend
