// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;

[[clang::annotate("pto::kernel")]]
void vla_pointer_alias(float *c, long blocks, const float *a) {
  using RowsPtr = float (*)[blocks];
  VecTile<float, 1, 256> x;
  for (long i = 0; i < blocks; ++i) {
    load(x, a, i);
    store(c, x, i);
  }
}
