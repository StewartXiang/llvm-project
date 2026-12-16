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
  enum Kind { Input, Buffer, Count, Predicate } Form;
  Element DType = Element::F32;
};

// Own all textual syntax, SSA naming and prologue placement here. Values
// never store Clang objects; a different printer can reuse the same lowering.
class Builder {
  std::string Aliases, Prologue, Body;
  std::map<TileType, unsigned> Types;
  std::set<Element> Globals;
  std::string ValidRows;
  std::map<std::pair<unsigned, unsigned>, std::string> Views;
  std::map<int, std::string> Constants;
  std::vector<std::string> Loops;
  unsigned Next = 0, Depth = 0, Count;
  std::string fresh();
  std::string constant(int V);
  unsigned typeId(TileType S);
  void line(const std::string &Text);
  std::string partition(unsigned Base, TileType S);

public:
  explicit Builder(unsigned Count) : Count(Count) {}
  Tile allocate(TileType S);
  void beginFor(int Step, const std::vector<Tile> &ScopeTiles);
  void endFor();
  void beginIf(unsigned Predicate);
  void otherwise();
  void endRegion();
  void transfer(const char *Op, bool Store, Tile T, unsigned Base);
  void compute(const char *Op, Tile Dst, const std::vector<Tile> &Inputs);
  std::string finish(std::string Name, const std::vector<Param> &Args) const;
};
} // namespace pto_frontend
