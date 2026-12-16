// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;

void release(const int *);

[[clang::annotate("pto::kernel")]]
void cleanup_constexpr(float *c, long blocks, const float *a) {
  constexpr int width __attribute__((cleanup(release))) = 256;
  VecTile<float, 1, width> x;
  for (long i = 0; i < blocks; ++i) {
    load(x, a, i);
    store(c, x, i);
  }
}
