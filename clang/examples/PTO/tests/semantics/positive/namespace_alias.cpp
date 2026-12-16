// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
namespace P = pto;
[[clang::annotate("pto::kernel")]]
void namespace_alias(const float *a, float *b, long n) {
  P::VecTile<float, 16, 64> x;
  for (long i = 0; i < n; ++i) {
    P::load(x, a, i);
    P::store(b, x, i);
  }
}
