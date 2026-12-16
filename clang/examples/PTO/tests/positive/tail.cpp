// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
[[clang::annotate("pto::kernel"), clang::annotate("pto::rows")]]
void tail(const float *a, const float *b, float *c, long height) {
  VecTile<float, 16, 64> x, y, out;
  for (long row = 0; row < height; row += 16) {
    load(x, a, row);
    load(y, b, row);
    add_into(out, x, y);
    store(c, out, row);
  }
}
