// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "PTOIRBuilder.h"
#include <cassert>
namespace pto_frontend {
using std::to_string;
static std::string arg(unsigned I) { return "%arg" + to_string(I); }
static std::string name(Tile T) { return "%t" + to_string(T.Id); }
static std::string vec(unsigned I) { return "!V" + to_string(I); }
static std::string part(unsigned I) { return "!P" + to_string(I); }
static std::string dtype(Element E) {
  return E == Element::F32 ? "f32" : "f16";
}
static std::string global(Element E) {
  return E == Element::F32 ? "!G" : "!G16";
}
std::string Builder::fresh() { return "%v" + to_string(Next++); }
std::string Builder::constant(long long V) {
  auto &Id = Constants[V];
  if (Id.empty()) {
    Id = fresh();
    Prologue +=
        "    " + Id + " = arith.constant " + to_string(V) + " : index\n";
  }
  return Id;
}
unsigned Builder::typeId(TileType S) {
  auto [It, New] = Types.emplace(S, Types.size());
  unsigned I = It->second;
  if (New) {
    const auto Suffix = "x" + to_string(S.Cols) + "x" + dtype(S.DType);
    Aliases += vec(I) + " = !pto.tile_buf<vec, " + to_string(S.Rows) + Suffix;
    if (S.DynamicRows)
      Aliases += ", valid=?x?";
    if (S.RowScalar)
      Aliases += ", valid=" + to_string(S.Rows) + "x1";
    if (S.Order == Layout::ColumnMajor)
      Aliases += ", blayout=col_major";
    Aliases += ">\n";
    Aliases += part(I) + " = !pto.partition_tensor_view<" +
               (S.DynamicRows ? "?" : to_string(S.Rows)) + Suffix + ">\n";
    Globals.insert(S.DType);
  }
  return I;
}
void Builder::line(const std::string &Text) {
  Body += std::string(4 + 2 * Depth, ' ') + Text + "\n";
}
Tile Builder::allocate(TileType S) {
  Tile T{Next++, S};
  if (S.DynamicRows) {
    // Materialize per iteration: the active height is defined inside the loop.
    return T;
  }
  line(name(T) + " = pto.alloc_tile : " + vec(typeId(S)));
  return T;
}
void Builder::beginFor(int Step, const std::vector<Tile> &ScopeTiles,
                       const std::string &Start, const std::string &End) {
  Loops.push_back(fresh());
  auto Stride = constant(Step ? Step : 1);
  line("scf.for " + Loops.back() + " = " + Start + " to " + End + " step " +
       Stride + " {");
  ++Depth;
  if (Step) {
    auto Remaining = fresh();
    ValidRows = fresh();
    line(Remaining + " = arith.subi " + End + ", " + Loops.back() + " : index");
    line(ValidRows + " = arith.minui " + Remaining + ", " + Stride +
         " : index");
    for (auto T : ScopeTiles) {
      assert(T.Type.DynamicRows);
      line(name(T) + " = pto.alloc_tile valid_row = " + ValidRows +
           " valid_col = " + constant(T.Type.Cols) + " : " +
           vec(typeId(T.Type)));
    }
  }
}
void Builder::endFor() {
  Loops.pop_back();
  endRegion();
}
void Builder::beginIf(const std::string &Cond) {
  line("scf.if " + Cond + " {");
  ++Depth;
}
std::string Builder::argValue(unsigned I) const {
  return "%arg" + to_string(I);
}
std::string Builder::boolConstant(bool V) {
  auto &Id = BoolConstants[V];
  if (Id.empty()) {
    Id = fresh();
    Prologue +=
        "    " + Id + " = arith.constant " + (V ? "true" : "false") + "\n";
  }
  return Id;
}
std::string Builder::compare(const char *Pred, const std::string &L,
                             const std::string &R) {
  auto D = fresh();
  line(D + " = arith.cmpi " + Pred + ", " + L + ", " + R + " : index");
  return D;
}
std::string Builder::arith(const char *Op, const std::string &L,
                           const std::string &R) {
  auto D = fresh();
  line(D + " = arith." + Op + " " + L + ", " + R + " : index");
  return D;
}
std::string Builder::select(const std::string &Cond, const std::string &T,
                            const std::string &F, const char *Ty) {
  auto D = fresh();
  line(D + " = arith.select " + Cond + ", " + T + ", " + F + " : " + Ty);
  return D;
}
std::string Builder::boolNot(const std::string &V) {
  auto D = fresh();
  line(D + " = arith.xori " + V + ", " + boolConstant(true) + " : i1");
  return D;
}
std::string Builder::boolAnd(const std::string &L, const std::string &R) {
  auto D = fresh();
  line(D + " = arith.andi " + L + ", " + R + " : i1");
  return D;
}
std::string Builder::boolOr(const std::string &L, const std::string &R) {
  auto D = fresh();
  line(D + " = arith.ori " + L + ", " + R + " : i1");
  return D;
}
std::string Builder::boolXor(const std::string &L, const std::string &R) {
  auto D = fresh();
  line(D + " = arith.xori " + L + ", " + R + " : i1");
  return D;
}
void Builder::otherwise() {
  --Depth;
  line("} else {");
  ++Depth;
}
void Builder::endRegion() {
  --Depth;
  line("}");
}
std::string Builder::pointerOffset(const std::string &Ptr, Element DType,
                                   long long Offset) {
  auto Key = std::make_tuple(Ptr, DType, Offset);
  auto It = Offsets.find(Key);
  if (It != Offsets.end())
    return It->second;
  auto C = constant(Offset);
  auto Id = fresh();
  Prologue += "    " + Id + " = pto.addptr " + Ptr + ", " + C + " : !pto.ptr<" +
              dtype(DType) + ">, index -> !pto.ptr<" + dtype(DType) + ">\n";
  Offsets[Key] = Id;
  return Id;
}
std::string Builder::partition(const std::string &Ptr, TileType S) {
  unsigned Id = typeId(S);
  auto R = constant(S.Rows), C = constant(S.Cols);
  auto &View = Views[{Ptr, Id}];
  if (View.empty()) {
    auto H = arg(Count);
    if (!S.DynamicRows) {
      H = fresh();
      Prologue +=
          "    " + H + " = arith.muli " + arg(Count) + ", " + R + " : index\n";
    }
    View = fresh();
    auto Unit = constant(1);
    Prologue += "    " + View + " = pto.make_tensor_view " + Ptr +
                ", shape = [" + H + ", " + C + "], strides = [" + C + ", " +
                Unit + "] : " + global(S.DType) + "\n";
  }
  auto Off = Loops.back();
  if (!S.DynamicRows) {
    Off = fresh();
    line(Off + " = arith.muli " + Loops.back() + ", " + R + " : index");
  }
  auto P = fresh();
  line(P + " = pto.partition_view " + View + ", offsets = [" + Off + ", " +
       constant(0) + "], sizes = [" + (S.DynamicRows ? ValidRows : R) + ", " +
       C + "] : " + global(S.DType) + " -> " + part(Id));
  return P;
}
void Builder::transfer(const char *Op, bool Store, Tile T,
                       const std::string &Ptr) {
  auto P = partition(Ptr, T.Type);
  auto Id = typeId(T.Type);
  auto Gm = P + " : " + part(Id), Local = name(T) + " : " + vec(Id);
  line(std::string(Op) + " ins(" + (Store ? Local : Gm) + ") outs(" +
       (Store ? Gm : Local) + ")");
}
void Builder::compute(const char *Op, Tile D, const std::vector<Tile> &Inputs) {
  std::string Names, TypeList;
  for (auto T : Inputs) {
    if (!Names.empty()) {
      Names += ", ";
      TypeList += ", ";
    }
    Names += name(T);
    TypeList += vec(typeId(T.Type));
  }
  line(std::string(Op) + " ins(" + Names + " : " + TypeList + ") outs(" +
       name(D) + " : " + vec(typeId(D.Type)) + ")");
}
std::string Builder::finish(std::string Name,
                            const std::vector<Param> &Args) const {
  assert(!Depth && Loops.empty());
  std::string IR = Aliases;
  for (auto E : Globals)
    IR += global(E) + " = !pto.tensor_view<?x?x" + dtype(E) + ">\n";
  IR += "module attributes {pto.target_arch = \"a5\"} {\n  func.func @" + Name +
        "(";
  for (unsigned I = 0; I < Args.size(); ++I) {
    if (I)
      IR += ", ";
    IR += arg(I) + ": ";
    IR += (Args[I].Form == Param::Count || Args[I].Form == Param::Scalar)
              ? "index"
          : Args[I].Form == Param::Predicate
              ? "i1"
              : "!pto.ptr<" + dtype(Args[I].DType) + ">";
  }
  return IR +
         ") attributes {pto.entry, pto.kernel_kind = #pto.kernel_kind<vector>} "
         "{\n" +
         Prologue + Body + "    return\n  }\n}\n";
}
} // namespace pto_frontend
