// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
[[clang::annotate("pto::kernel")]]
void bool_compare(const float *a, float *b, long n, bool write) {
  VecTile<float, 16, 64> x;
  for (long i = 0; i < n; ++i) {
    load(x, a, i);
    if (write == true) store(b, x, i);
    if (write != (n > 0)) store(b, x, i);
  }
}
