// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
[[clang::annotate("pto::kernel")]]
void array_tile(const float *a, float *b, long n) {
  VecTile<float, 16, 64> xs[2];
  for (long i = 0; i < n; ++i) {
    load(xs[0], a, i);
    store(b, xs[0], i);
  }
}
