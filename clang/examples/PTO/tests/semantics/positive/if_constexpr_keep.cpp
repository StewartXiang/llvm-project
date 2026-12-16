// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
void unsupported() { int z = 1; }
[[clang::annotate("pto::kernel")]]
void if_constexpr_keep(const float *a, float *b, long n) {
  VecTile<float, 16, 64> x, y;
  for (long i = 0; i < n; ++i) {
    load(x, a, i);
    if constexpr (true) {
      add_into(y, x, x);
      store(b, y, i);
    } else {
      unsupported();
    }
  }
}
