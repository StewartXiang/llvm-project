// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;

template <class V> void combine(V &dst, const V &a, const V &b) {
  if constexpr (sizeof(V) > 0) {
    add_into(dst, a, b);
  } else {
    add_into(dst, b, a);
  }
}

[[clang::annotate("pto::kernel")]]
void vector_add(const float *a, const float *b, float *c, long blocks) {
  VecTile<float, 1, 256> x, y, out;
  for (long i = 0; i < blocks; ++i) {
    load(x, a, i);
    load(y, b, i);
    combine(out, x, y);
    store(c, out, i);
  }
}
