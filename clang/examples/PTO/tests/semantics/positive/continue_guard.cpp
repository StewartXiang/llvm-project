// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
[[clang::annotate("pto::kernel")]]
void continue_guard(const float *a, float *b, long n, bool skip) {
  VecTile<float, 16, 64> x;
  for (long i = 0; i < n; ++i) {
    if (i == 1 && skip) continue;
    load(x, a, i);
    store(b, x, i);
  }
}
