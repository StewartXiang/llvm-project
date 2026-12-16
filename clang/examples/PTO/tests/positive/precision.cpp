// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
[[clang::annotate("pto::kernel")]]
void precision(const float *a, float *b, const _Float16 *c, _Float16 *d, long n) {
  VecTile<float, 16, 64> x;
  VecTile<_Float16, 16, 64> y;
  for (long i = 0; i < n; ++i) {
    load(x, a, i);
    store(b, x, i);
    load(y, c, i);
    store(d, y, i);
  }
}
