// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;

template <class V> void inner(V &dst, const V &a, const V &b) {
  add_into(dst, b, a);
}

template <class V> void combine(V &dst, const V &a, const V &b) {
  inner(dst, b, a);
}

[[clang::annotate("pto::kernel")]]
void nested(const float *a, const float *b, float *c, long blocks) {
  VecTile<float, 1, 256> x, y, out;
  for (long i = 0; i < blocks; ++i) {
    load(x, a, i);
    load(y, b, i);
    combine(out, x, y);
    store(c, out, i);
  }
}
