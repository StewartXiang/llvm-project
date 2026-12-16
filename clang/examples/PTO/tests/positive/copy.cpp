// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;

[[clang::annotate("pto::kernel")]]
void copy(float *c, long blocks, const float *a) {
  VecTile<float, 1, 256> rows;
  for (long i = 0; i < blocks; ++i) {
    load(rows, a, i);
    store(c, rows, i);
  }
}
