// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
[[clang::annotate("pto::kernel")]]
void ternary(const float *a, float *b, long n, bool write) {
  const long k = n > 2 ? 3 : n;
  const bool active = n > 0 ? write : false;
  VecTile<float, 16, 64> x;
  for (long i = 0; i < k; ++i) {
    load(x, a, i);
    if (active) {
      store(b, x, i);
    }
  }
}
