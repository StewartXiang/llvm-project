// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
[[clang::annotate("pto::kernel")]]
void continue_loop(const float *a, float *b, long n, bool skip) {
  VecTile<float, 16, 64> x;
  for (long i = 0; i < n; ++i) {
    load(x, a, i);
    if (skip) {
      if (n > 0) continue;
    }
    store(b, x, i);
  }
}
