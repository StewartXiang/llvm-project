// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
template <class V>
void rd(const float *src, V &dst, long i) {
  load(dst, src, i);
}
[[clang::annotate("pto::kernel")]]
void helper_const_narrow(const float *a, float *c, long n) {
  VecTile<float, 16, 64> x;
  for (long i = 0; i < n; ++i) {
    rd(c, x, i);
    store(c, x, i);
  }
}
