// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
[[clang::annotate("pto::kernel")]]
void return_in_loop(const float *a, float *b, long n, bool stop) {
  VecTile<float, 16, 64> x;
  for (long i = 0; i < n; ++i) {
    load(x, a, i);
    if (stop) return;
    store(b, x, i);
  }
}
