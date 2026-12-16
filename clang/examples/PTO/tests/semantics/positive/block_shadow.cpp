// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
[[clang::annotate("pto::kernel")]]
void block_shadow(const float *a, const float *b, float *c, float *d,
                  long n) {
  VecTile<float, 16, 64> x;
  for (long i = 0; i < n; ++i) {
    {
      VecTile<float, 8, 64> x;
      load(x, b, i);
      store(c, x, i);
    }
    load(x, a, i);
    store(d, x, i);
  }
}
