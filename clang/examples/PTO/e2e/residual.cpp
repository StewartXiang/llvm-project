// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;

[[clang::annotate("pto::kernel"), clang::annotate("pto::rows")]]
void residual(const float *a, const float *b, const float *c, float *out,
              long height) {
  VecTile<float, 16, 64> x, y, z, sum, result;
  for (long row = 0; row < height; row += 16) {
    load(x, a, row);
    load(y, b, row);
    load(z, c, row);
    add_into(sum, x, y);
    sub_into(result, sum, z);
    store(out, result, row);
  }
}
