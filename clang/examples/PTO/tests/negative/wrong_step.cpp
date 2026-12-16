// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
[[clang::annotate("pto::kernel"), clang::annotate("pto::rows")]]
void wrong_step(const float *a, float *b, long n) {
  VecTile<float, 16, 64> x;
  for (long i = 0; i < n; i += 8) {
    load(x, a, i);
    store(b, x, i);
  }
}
