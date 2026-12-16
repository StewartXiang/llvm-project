// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
using V = VecTile<float, 16, 64>;
[[clang::annotate("pto::kernel")]]
void const_auto_write(const float *a, float *b, long n) {
  V x, y;
  for (long i = 0; i < n; ++i) {
    load(x, a, i);
    load(y, a, i);
    const auto &src = x;
    add_into<const V>(src, x, y);
    store(b, x, i);
  }
}
