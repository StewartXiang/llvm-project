// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;

[[clang::annotate("pto::kernel")]]
void reuse(const float *a, float *c, long blocks) {
  VecTile<float, 1, 256> x, y;
  for (long i = 0; i < blocks; ++i) {
    load(x, a, i);
    load(y, a, i);
    add_into(x, x, y);
    store(c, x, i);
  }
}
