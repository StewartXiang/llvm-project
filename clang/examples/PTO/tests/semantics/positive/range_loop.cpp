// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
[[clang::annotate("pto::kernel")]]
void range_loop(const float *a, float *b, long n, long start, long end) {
  VecTile<float, 16, 64> x;
  for (long i = start; i < end; ++i) {
    load(x, a, i);
    store(b, x, i);
  }
}
