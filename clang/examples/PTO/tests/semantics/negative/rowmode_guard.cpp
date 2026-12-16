// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
[[clang::annotate("pto::kernel"), clang::annotate("pto::rows")]]
void rowmode_guard(const float *a, float *b, long h) {
  if (h == 0) return;
  VecTile<float, 16, 64> x;
  for (long row = 0; row < h; row += 16) {
    load(x, a, row);
    store(b, x, row);
  }
}
