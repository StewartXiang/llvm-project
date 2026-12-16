// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
[[clang::annotate("pto::kernel")]]
void mismatch(const float *a, _Float16 *b, long n) {
  VecTile<_Float16, 16, 64> x;
  for (long i = 0; i < n; ++i) {
    load(x, a, i);
    store(b, x, i);
  }
}
