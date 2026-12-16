// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
void bad() { int z = 1; }
[[clang::annotate("pto::kernel")]]
void selected_branch(const float *a, float *b, long n) {
  VecTile<float, 16, 64> x;
  for (long i = 0; i < n; ++i) {
    load(x, a, i);
    if constexpr (false) {
      store(b, x, i);
    } else {
      bad();
    }
  }
}
