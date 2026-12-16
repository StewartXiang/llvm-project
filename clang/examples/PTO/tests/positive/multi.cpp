// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;

[[clang::annotate("pto::kernel")]]
void multi(const float *a, float *c, const float *b, long blocks,
           float *e, const float *d) {
  VecTile<float, 1, 256> x, y, z, first, second;
  for (long i = 0; i < blocks; ++i) {
    load(x, a, i);
    load(y, b, i);
    load(z, d, i);
    add_into(first, x, y);
    store(c, first, i);
    add_into(second, y, z);
    store(e, second, i);
  }
}
