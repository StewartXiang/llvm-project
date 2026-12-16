// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once
#include <map>
#include <set>
#include <string>
#include <vector>

namespace pto_frontend {
struct Shape {
  int Rows, Cols;
  bool operator==(Shape S) const { return Rows == S.Rows && Cols == S.Cols; }
};
struct Tile {
  unsigned Id;
  Shape Size;
};
enum class Param { Input, Buffer, Count, Predicate };

// Own all textual syntax, SSA naming and prologue placement here. Values
// never store Clang objects; a different printer can reuse the same lowering.
class Builder {
  std::string Aliases, Prologue, Body;
  std::map<std::pair<int, int>, unsigned> Shapes;
  std::map<std::pair<unsigned, unsigned>, std::string> Views;
  std::map<int, std::string> Constants;
  std::vector<std::string> Loops;
  unsigned Next = 0, Depth = 0, Count;
  std::string fresh();
  std::string constant(int V);
  unsigned shapeId(Shape S);
  void line(const std::string &Text);
  std::string partition(unsigned Base, Shape S);

public:
  explicit Builder(unsigned Count) : Count(Count) {}
  Tile allocate(Shape S);
  void beginFor();
  void endFor();
  void beginIf(unsigned Predicate);
  void otherwise();
  void endRegion();
  void load(Tile Dst, unsigned Base);
  void store(unsigned Base, Tile Src);
  void binary(const char *Op, Tile Dst, Tile Left, Tile Right);
  std::string finish(std::string Name, const std::vector<Param> &Args) const;
};
} // namespace pto_frontend
