// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef CLANG_EXAMPLES_PTO_TILE_H
#define CLANG_EXAMPLES_PTO_TILE_H

namespace pto {
// Semantic handles, not CPU storage. Block k begins at k * Rows * Cols.
template <class T, int Rows, int Cols> struct VecTile {
  static_assert(Rows > 0 && Cols > 0);
  VecTile() = default;
  VecTile(const VecTile &) = delete;
  VecTile &operator=(const VecTile &) = delete;
};

template <class V>
[[clang::annotate("pto.load")]] void load(V &, const float *, long);
template <class V>
[[clang::annotate("pto.add")]] void add_into(V &, const V &, const V &);
template <class V>
[[clang::annotate("pto.store")]] void store(float *, const V &, long);
} // namespace pto
#endif
