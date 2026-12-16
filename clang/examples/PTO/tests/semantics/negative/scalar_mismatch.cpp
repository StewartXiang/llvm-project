// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
[[clang::annotate("pto::kernel")]]
void scalar_mismatch(const float *a, float *b, long n, bool write) {
  const long count = write;
  VecTile<float, 16, 64> x;
  for (long i = 0; i < count; ++i) {
    load(x, a, i);
    store(b, x, i);
  }
}
