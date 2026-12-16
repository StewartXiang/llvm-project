// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;

[[clang::annotate("pto::kernel")]]
void vector_add(const float *a, const float *b, float *c, long blocks) {
  constexpr int W = 16 * 2;
  using V = VecTile<float, 32, W>;
  V out;
  V y, x;
  for (long i = 0; i < blocks; ++i) {
    load(y, b, i);
    load(x, a, i);
    add_into(out, x, y);
    store(c, out, i);
  }
}
