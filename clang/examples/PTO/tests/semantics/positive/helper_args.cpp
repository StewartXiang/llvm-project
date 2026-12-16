// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
template <class V>
void copy_block(V &dst, const float *src, long i) {
  load(dst, src, i);
}
template <class V>
void add_block(V &dst, const V &x, const V &y) {
  add_into(dst, x, y);
}
[[clang::annotate("pto::kernel")]]
void helper_args(const float *a, const float *b, float *c, long n) {
  VecTile<float, 16, 64> x, y, out;
  for (long i = 0; i < n; ++i) {
    copy_block(x, a, i);
    copy_block(y, b, i);
    add_block<VecTile<float, 16, 64>>(out, x, y);
    store(c, out, i);
  }
}
