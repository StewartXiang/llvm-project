// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;

[[clang::annotate("pto::kernel")]]
void branches(bool choose, const float *a, long blocks, const float *b,
              bool save, float *c, float *d) {
  VecTile<float, 1, 256> x, y, out;
  for (long i = 0; i < blocks; ++i) {
    load(x, a, i);
    load(y, b, i);
    if (choose) {
      add_into(out, x, y);
      store(c, out, i);
    } else {
      store(c, x, i);
    }
    if (save) {
      store(d, y, i);
    }
  }
}
