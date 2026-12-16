// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
using T = VecTile<float, 16, 64>;
[[clang::annotate("pto::kernel")]]
void explicit_const_load(const float *a, float *b, long n) {
  T x;
  for (long i = 0; i < n; ++i) {
    load<const T>(x, a, i);
    store(b, x, i);
  }
}
