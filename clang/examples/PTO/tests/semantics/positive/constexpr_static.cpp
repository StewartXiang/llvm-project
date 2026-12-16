// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
constexpr int R = 4 * 4;
constexpr int C = 64;
[[clang::annotate("pto::kernel")]]
void constexpr_static(const float *a, float *b, long n) {
  static_assert(R * C == 1024);
  VecTile<float, R, C> x;
  for (long i = 0; i < n; ++i) {
    load(x, a, i);
    store(b, x, i);
  }
}
