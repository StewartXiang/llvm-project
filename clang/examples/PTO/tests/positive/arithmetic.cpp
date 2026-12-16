// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
[[clang::annotate("pto::kernel")]]
void arithmetic(const float *a, const float *b, float *c, long blocks) {
  VecTile<float, 1, 256> x, y, tmp, out;
  for (long i = 0; i < blocks; ++i) {
    load(x, a, i);
    load(y, b, i);
    neg_into(tmp, x);
    sub_into(out, tmp, y);
    store(c, out, i);
  }
}
