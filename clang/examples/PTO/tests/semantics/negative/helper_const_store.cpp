// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
template <class V>
void wr(const float *dst, V &x, long i) {
  store(dst, x, i);
}
[[clang::annotate("pto::kernel")]]
void helper_const_store(const float *a, float *c, long n) {
  VecTile<float, 16, 64> x;
  for (long i = 0; i < n; ++i) {
    load(x, a, i);
    wr(c, x, i);
  }
}
