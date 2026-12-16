// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;

[[clang::annotate("pto::kernel")]]
void cast_bound(const float *a, const float *b, float *c, long blocks) {
  VecTile<float, 1, 256> x, y, out;
  for (long i = 0; i < (short)blocks; ++i) {
    load(x, a, i);
    load(y, b, i);
    add_into(out, x, y);
    store(c, out, i);
  }
}
