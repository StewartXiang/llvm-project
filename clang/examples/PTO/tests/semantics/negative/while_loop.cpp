// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
[[clang::annotate("pto::kernel")]]
void while_loop(const float *a, float *b, long n) {
  VecTile<float, 16, 64> x;
  long i = 0;
  while (i < n) {
    load(x, a, i);
    store(b, x, i);
    ++i;
  }
}
