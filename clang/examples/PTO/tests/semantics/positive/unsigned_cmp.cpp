// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
[[clang::annotate("pto::kernel")]]
void unsigned_cmp(const float *a, float *b, long n) {
  VecTile<float, 16, 64> x;
  for (long i = 0; i < n; ++i) {
    load(x, a + 2147483648u, i);
    if (4294967295u > 0u) {
      store(b, x, i);
    }
  }
}
