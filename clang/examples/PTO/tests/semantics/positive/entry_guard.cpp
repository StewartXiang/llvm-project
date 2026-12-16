// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
[[clang::annotate("pto::kernel")]]
void entry_guard(const float *a, float *b, long n, bool write) {
  if (n == 0) return;
  if (!write) return;
  VecTile<float, 16, 64> x;
  for (long i = 0; i < n; ++i) {
    load(x, a, i);
    store(b, x, i);
  }
}
