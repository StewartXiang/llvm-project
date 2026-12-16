// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;

[[clang::annotate("pto::kernel")]]
void two_loops(const float *a, const float *b, float *c, long blocks) {
  VecTile<float, 1, 256> x;
  for (long i = 0; i < blocks; ++i) {
    load(x, a, i);
    store(c, x, i);
  }
  for (long j = 0; j < blocks; ++j) {
    load(x, b, j);
    store(c, x, j);
  }
}
