// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
template <class V>
bool flush(float *c, V &x, long i) {
  store(c, x, i);
  return true;
}
[[clang::annotate("pto::kernel")]]
void trailing_continue_effect(const float *a, float *b, float *c, long n) {
  VecTile<float, 16, 64> x;
  for (long i = 0; i < n; ++i) {
    load(x, a, i);
    store(b, x, i);
    if (flush(c, x, i)) continue;
  }
}
