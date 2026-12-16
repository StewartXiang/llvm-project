// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
int helper() { return 1; }
[[clang::annotate("pto::kernel")]]
void nonvoid_helper(const float *a, float *b, long n) {
  VecTile<float, 16, 64> x;
  for (long i = 0; i < n; ++i) {
    helper();
    load(x, a, i);
    store(b, x, i);
  }
}
