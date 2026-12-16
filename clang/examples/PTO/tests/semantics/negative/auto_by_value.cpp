// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
[[clang::annotate("pto::kernel")]]
void auto_by_value(const float *a, float *b, long n) {
  VecTile<float, 16, 64> x;
  auto y = x;
  for (long i = 0; i < n; ++i) {
    load(y, a, i);
    store(b, y, i);
  }
}
