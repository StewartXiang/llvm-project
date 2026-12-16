// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
[[clang::annotate("pto::kernel")]]
void else_init(const float *a, const float *b, float *c, long n, bool write) {
  VecTile<float, 16, 64> x;
  for (long i = 0; i < n; ++i) {
    if (write) {
      load(x, a, i);
    } else {
      load(x, b, i);
    }
    store(c, x, i);
  }
}
