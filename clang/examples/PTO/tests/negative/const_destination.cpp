// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
using T = VecTile<float, 1, 256>;
void overwrite(const T &dst, const T &a, const T &b) {
  add_into<const T>(dst, a, b);
}
[[clang::annotate("pto::kernel")]]
void k(const float *a, const float *b, float *c, long blocks) {
  T x, y, z;
  for (long i = 0; i < blocks; ++i) {
    load(x, a, i);
    load(y, a, i);
    load(z, b, i);
    overwrite(x, y, z);
    store(c, x, i);
  }
}
