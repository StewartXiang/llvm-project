// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
template <class V>
void copy_one(V &dst, const float *src, long i) {
  load(dst, src, i);
}
[[clang::annotate("pto::kernel")]]
void helper_two_shapes(const float *a, const float *b, float *c, float *d,
                       long n) {
  VecTile<float, 16, 64> x;
  VecTile<float, 32, 32> y;
  for (long i = 0; i < n; ++i) {
    copy_one(x, a, i);
    copy_one(y, b, i);
    store(c, x, i);
    store(d, y, i);
  }
}
