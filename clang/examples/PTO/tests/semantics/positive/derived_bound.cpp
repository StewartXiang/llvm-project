// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
[[clang::annotate("pto::kernel")]]
void derived_bound(const float *a, float *b, long n) {
  const long limit = n - 1;
  VecTile<float, 16, 64> x;
  for (long i = 0; i < limit; ++i) {
    load(x, a, i);
    store(b, x, i);
  }
}
