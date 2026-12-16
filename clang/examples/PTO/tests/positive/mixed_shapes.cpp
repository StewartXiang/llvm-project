// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;

[[clang::annotate("pto::kernel")]]
void mixed_shapes(const float *a, const float *b, float *c, long blocks, float *d) {
  VecTile<float, 16, 64> x;
  VecTile<float, 32, 32> y;
  for (long i = 0; i < blocks; ++i) {
    load(x, a, i);
    store(c, x, i);
    load(y, b, i);
    store(d, y, i);
  }
}
