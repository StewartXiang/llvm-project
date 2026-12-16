// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once
namespace pto {
// Semantic handles, not CPU storage. Block k begins at k * Rows * Cols.
enum class Layout { RowMajor, ColumnMajor };
template <class T, int Rows, int Cols, Layout Order = Layout::RowMajor>
struct VecTile {
  static_assert(Rows > 0 && Cols > 0);
  VecTile() = default;
  VecTile(const VecTile &) = delete;
  VecTile &operator=(const VecTile &) = delete;
};

// One scalar per row, padded to an A5 f32 vector block in local memory.
template <int Rows> struct RowValues {
  static_assert(Rows > 0);
  RowValues() = default;
  RowValues(const RowValues &) = delete;
  RowValues &operator=(const RowValues &) = delete;
};
} // namespace pto
