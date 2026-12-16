// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
[[clang::annotate("pto::kernel"), clang::annotate("pto::rows")]]
void row_scope(const float *a, float *c, long height) {
  { VecTile<float, 16, 64> scratch; }
  if constexpr (true) {
    VecTile<float, 8, 64> unused;
  }
  if constexpr (true) VecTile<float, 4, 64> bare;
  VecTile<float, 32, 32> x;
  for (long row = 0; row < height; row += 32) {
    load(x, a, row);
    store(c, x, row);
  }
}
