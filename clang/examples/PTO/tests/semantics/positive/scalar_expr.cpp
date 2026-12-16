// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
[[clang::annotate("pto::kernel")]]
void scalar_expr(const float *a, float *b, long n, bool write) {
  const long limit = n - 1;
  const bool active = write && (n > 1);
  VecTile<float, 16, 64> x;
  for (long i = 0; i < n; ++i) {
    load(x, a, i);
    if (i < limit && active) {
      store(b, x, i);
    }
  }
}
