// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;

[[clang::annotate("pto::kernel")]]
void conditional_init(const float *a, float *c, long blocks, bool write) {
  VecTile<float, 1, 256> x;
  for (long i = 0; i < blocks; ++i) {
    if (write) {
      load(x, a, i);
    }
    store(c, x, i);
  }
}
