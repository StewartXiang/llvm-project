// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
[[clang::annotate("pto::kernel")]]
void pointer_offset(const float *a, float *b, long n) {
  VecTile<float, 16, 64> x;
  for (long i = 0; i < n; ++i) {
    load(x, a + 1024, i);
    store(b + 1024, x, i);
  }
}
