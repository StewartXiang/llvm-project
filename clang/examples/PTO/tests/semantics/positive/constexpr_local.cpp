// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
[[clang::annotate("pto::kernel")]]
void constexpr_local(const float *a, float *b, long n) {
  constexpr long R = 8;
  constexpr bool pick = true;
  VecTile<float, R * 2, 64> x, y;
  for (long i = 0; i < n; ++i) {
    load(x, a, i);
    if constexpr (pick) {
      add_into(y, x, x);
    }
    store(b, y, i);
  }
}
