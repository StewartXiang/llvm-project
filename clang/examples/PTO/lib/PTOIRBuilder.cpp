// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "PTOIRBuilder.h"
#include <cassert>

namespace pto_frontend {
using std::to_string;
static std::string arg(unsigned I) { return "%arg" + to_string(I); }
static std::string name(Tile T) { return "%t" + to_string(T.Id); }
static std::string vec(unsigned I) { return "!V" + to_string(I); }
static std::string part(unsigned I) { return "!P" + to_string(I); }
std::string Builder::fresh() { return "%v" + to_string(Next++); }
std::string Builder::constant(int V) {
  auto &Id = Constants[V];
  if (Id.empty()) {
    Id = fresh();
    Prologue +=
        "    " + Id + " = arith.constant " + to_string(V) + " : index\n";
  }
  return Id;
}
unsigned Builder::shapeId(Shape S) {
  auto [It, New] =
      Shapes.emplace(std::make_pair(S.Rows, S.Cols), Shapes.size());
  unsigned I = It->second;
  if (New) {
    auto Dims = to_string(S.Rows) + "x" + to_string(S.Cols) + "xf32>\n";
    Aliases += vec(I) + " = !pto.tile_buf<vec, " + Dims;
    Aliases += part(I) + " = !pto.partition_tensor_view<" + Dims;
  }
  return I;
}
void Builder::line(const std::string &Text) {
  Body += std::string(4 + 2 * Depth, ' ') + Text + "\n";
}
Tile Builder::allocate(Shape S) {
  Tile T{Next++, S};
  line(name(T) + " = pto.alloc_tile : " + vec(shapeId(S)));
  return T;
}
void Builder::beginFor() {
  Loops.push_back(fresh());
  auto Zero = constant(0);
  auto One = constant(1);
  line("scf.for " + Loops.back() + " = " + Zero + " to " + arg(Count) +
       " step " + One + " {");
  ++Depth;
}
void Builder::endFor() {
  Loops.pop_back();
  endRegion();
}
void Builder::beginIf(unsigned P) {
  line("scf.if " + arg(P) + " {");
  ++Depth;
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
std::string Builder::partition(unsigned Base, Shape S) {
  unsigned Id = shapeId(S);
  auto R = constant(S.Rows), C = constant(S.Cols);
  auto &View = Views[{Base, Id}];
  if (View.empty()) {
    auto H = fresh();
    View = fresh();
    Prologue +=
        "    " + H + " = arith.muli " + arg(Count) + ", " + R + " : index\n";
    Prologue += "    " + View + " = pto.make_tensor_view " + arg(Base) +
                ", shape = [" + H + ", " + C + "], strides = [" + C + ", " +
                constant(1) + "] : !G\n";
  }
  auto Off = fresh(), P = fresh();
  line(Off + " = arith.muli " + Loops.back() + ", " + R + " : index");
  line(P + " = pto.partition_view " + View + ", offsets = [" + Off + ", " +
       constant(0) + "], sizes = [" + R + ", " + C + "] : !G -> " + part(Id));
  return P;
}
void Builder::load(Tile T, unsigned Base) {
  auto P = partition(Base, T.Size);
  auto Id = shapeId(T.Size);
  line("pto.tload ins(" + P + " : " + part(Id) + ") outs(" + name(T) + " : " +
       vec(Id) + ")");
}
void Builder::store(unsigned Base, Tile T) {
  auto P = partition(Base, T.Size);
  auto Id = shapeId(T.Size);
  line("pto.tstore ins(" + name(T) + " : " + vec(Id) + ") outs(" + P + " : " +
       part(Id) + ")");
}
void Builder::binary(const char *Op, Tile D, Tile A, Tile B) {
  assert(D.Size == A.Size && D.Size == B.Size);
  auto V = vec(shapeId(D.Size));
  line(std::string(Op) + " ins(" + name(A) + ", " + name(B) + " : " + V + ", " +
       V + ") outs(" + name(D) + " : " + V + ")");
}
std::string Builder::finish(std::string Name,
                            const std::vector<Param> &Args) const {
  assert(!Depth && Loops.empty());
  std::string IR = Aliases +
                   "!G = !pto.tensor_view<?x?xf32>\nmodule attributes "
                   "{pto.target_arch = \"a5\"} {\n  func.func @" +
                   Name + "(";
  for (unsigned I = 0; I < Args.size(); ++I) {
    if (I)
      IR += ", ";
    IR += arg(I) + ": ";
    IR += Args[I] == Param::Count       ? "index"
          : Args[I] == Param::Predicate ? "i1"
                                        : "!pto.ptr<f32>";
  }
  return IR +
         ") attributes {pto.entry, pto.kernel_kind = #pto.kernel_kind<vector>} "
         "{\n" +
         Prologue + Body + "    return\n  }\n}\n";
}
} // namespace pto_frontend
