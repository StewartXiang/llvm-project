// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;

[[clang::annotate("pto::kernel")]]
void vector_add(const float *a, const float *b, float *c, long blocks) {
  using V = VecTile<float, 1, blocks>;
  V x, y, out;
  for (long i = 0; i < blocks; ++i) {
    load(x, a, i);
    load(y, b, i);
    add_into(out, x, y);
    store(c, out, i);
  }
}
