// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
[[clang::annotate("pto::kernel")]]
void static_assert_fail(const float *a, float *b, long n) {
  static_assert(16 * 64 == 1000, "capacity mismatch");
  VecTile<float, 16, 64> x;
  for (long i = 0; i < n; ++i) {
    load(x, a, i);
    store(b, x, i);
  }
}
