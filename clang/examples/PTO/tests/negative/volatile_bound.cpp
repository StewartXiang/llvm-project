// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
[[clang::annotate("pto::kernel")]]
void copy(const float *a, float *out, volatile long n) {
  VecTile<float, 1, 256> t;
  for (long i = 0; i < n; ++i) {
    load(t, a, i);
    store(out, t, i);
  }
}
