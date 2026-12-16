// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
[[clang::annotate("pto::kernel")]]
void ternary_div(const float *a, float *b, long n, long d) {
  VecTile<float, 16, 64> x;
  const long q = d != 0 ? n / d : 0;
  for (long i = 0; i < n; ++i) {
    load(x, a, i);
    if (q > 0) store(b, x, i);
  }
}
