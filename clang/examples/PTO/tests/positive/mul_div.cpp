// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
[[clang::annotate("pto::kernel")]]
void mul_div(const float *a, const float *b, float *out, long blocks) {
  VecTile<float, 16, 64> x, y, product, result;
  for (long i = 0; i < blocks; ++i) {
    load(x, a, i);
    load(y, b, i);
    mul_into(product, x, y);
    div_into(result, product, y);
    store(out, result, i);
  }
}
