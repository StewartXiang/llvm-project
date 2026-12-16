// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
[[clang::annotate("pto::kernel")]]
void conditions(const float *a, const float *b, float *c, long n, bool write) {
  VecTile<float, 16, 64> x, y;
  for (long i = 0; i < n; ++i) {
    load(x, a, i);
    load(y, b, i);
    if (n > 1 && write) {
      add_into(x, x, y);
    }
    if (!write) {
      store(c, x, i);
    }
    if (i < n) {
      store(c, x, i);
    }
    if (n == 1 || write) {
      store(c, x, i);
    }
  }
}
