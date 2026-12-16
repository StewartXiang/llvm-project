// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
template <class V>
void load_block(V &dst, const float *src, long i) {
  load(dst, src, i);
}
[[clang::annotate("pto::kernel")]]
void guard_cond(const float *a, const float *b, float *c, long blocks,
                bool write) {
  if (blocks == 0) return;
  if (!write) return;
  VecTile<float, 16, 64> x, y;
  for (long i = 0; i < blocks; ++i) {
    load_block(x, a, i);
    load_block(y, b, i);
    if (blocks > 1) {
      add_into(x, x, y);
    }
    store(c, x, i);
  }
}
