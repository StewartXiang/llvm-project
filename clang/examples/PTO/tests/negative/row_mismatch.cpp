// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
[[clang::annotate("pto::kernel")]]
void wrong(const float *a, float *out, long n) {
  VecTile<float, 16, 64> x;
  RowValues<8> peak;
  for (long i = 0; i < n; ++i) {
    load(x, a, i);
    row_max(peak, x);
    store(out, x, i);
  }
}
