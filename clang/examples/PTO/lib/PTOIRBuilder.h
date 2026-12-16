// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <vector>

namespace pto_frontend {
enum class Element { F32, F16 };
enum class Layout { RowMajor, ColumnMajor };
struct TileType {
  int Rows, Cols;
  Element DType;
  Layout Order = Layout::RowMajor;
  bool DynamicRows = false;
  bool RowScalar = false;
  auto key() const {
    return std::tie(Rows, Cols, DType, Order, DynamicRows, RowScalar);
  }
  bool operator==(const TileType &S) const { return key() == S.key(); }
  bool operator<(const TileType &S) const { return key() < S.key(); }
};
struct Tile {
  unsigned Id;
  TileType Type;
};
struct Param {
  enum Kind { Input, Buffer, Count, Predicate, Scalar } Form;
  Element DType = Element::F32;
};

// Own all textual syntax, SSA naming and prologue placement here. Values
// never store Clang objects; a different printer can reuse the same lowering.
class Builder {
  std::string Aliases, Prologue, Body;
  std::map<TileType, unsigned> Types;
  std::set<Element> Globals;
  std::string ValidRows;
  std::map<std::pair<std::string, unsigned>, std::string> Views;
  std::map<std::tuple<std::string, Element, long long>, std::string> Offsets;
  std::map<long long, std::string> Constants;
  std::map<bool, std::string> BoolConstants;
  std::vector<std::string> Loops;
  unsigned Next = 0, Depth = 0, Count;
  std::string fresh();
  std::string constant(long long V);
  unsigned typeId(TileType S);
  void line(const std::string &Text);
  std::string partition(const std::string &Ptr, TileType S);

public:
  explicit Builder(unsigned Count) : Count(Count) {}
  Tile allocate(TileType S);
  void beginFor(int Step, const std::vector<Tile> &ScopeTiles,
                const std::string &Start, const std::string &End);
  void endFor();
  void beginIf(const std::string &Cond);
  void otherwise();
  void endRegion();
  void transfer(const char *Op, bool Store, Tile T, const std::string &Ptr);
  std::string pointerOffset(const std::string &Ptr, Element DType,
                            long long Offset);
  void compute(const char *Op, Tile Dst, const std::vector<Tile> &Inputs);
  std::string argValue(unsigned I) const;
  std::string indexConstant(long long V) { return constant(V); }
  std::string loopIndex() const { return Loops.back(); }
  std::string boolConstant(bool V);
  std::string boolNot(const std::string &V);
  std::string boolAnd(const std::string &L, const std::string &R);
  std::string boolOr(const std::string &L, const std::string &R);
  std::string boolXor(const std::string &L, const std::string &R);
  std::string compare(const char *Pred, const std::string &L,
                      const std::string &R);
  std::string arith(const char *Op, const std::string &L, const std::string &R);
  std::string select(const std::string &Cond, const std::string &T,
                     const std::string &F, const char *Ty);
  std::string finish(std::string Name, const std::vector<Param> &Args) const;
};
} // namespace pto_frontend
