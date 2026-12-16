// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
using V = VecTile<float, 16, 64>;
using W = V;
[[clang::annotate("pto::kernel")]]
void alias(const float *a, float *b, long n) {
  W x;
  for (long i = 0; i < n; ++i) {
    load(x, a, i);
    store(b, x, i);
  }
}
