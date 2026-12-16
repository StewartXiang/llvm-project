// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
template <class V>
void load_from(const float *src, V &dst, long i) {
  load(dst, src, i);
}
[[clang::annotate("pto::kernel")]]
void helper_pointer_offset(const float *a, float *b, long n) {
  VecTile<float, 16, 64> x;
  for (long i = 0; i < n; ++i) {
    load_from(a + 1024, x, i);
    store(b, x, i);
  }
}
