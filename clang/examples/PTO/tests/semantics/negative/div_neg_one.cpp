// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
[[clang::annotate("pto::kernel")]]
void div_neg_one(const float *a, float *b, long n, long d) {
  VecTile<float, 16, 64> x;
  for (long i = 0; i < n; ++i) {
    load(x, a, i);
    if (d != (-9223372036854775807L - 1) && d / -1 > 0)
      store(b, x, i);
  }
}
