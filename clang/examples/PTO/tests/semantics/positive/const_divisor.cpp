// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
[[clang::annotate("pto::kernel")]]
void const_divisor(const float *a, float *b, long n) {
  const long half = n / 2;
  VecTile<float, 16, 64> x;
  for (long i = 0; i < half; ++i) {
    load(x, a, i);
    store(b, x, i);
  }
}
