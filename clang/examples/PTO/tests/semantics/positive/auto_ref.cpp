// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
[[clang::annotate("pto::kernel")]]
void auto_ref(const float *a, float *b, long n) {
  VecTile<float, 16, 64> x;
  for (long i = 0; i < n; ++i) {
    auto &dst = x;
    const auto &src = x;
    load(dst, a, i);
    store(b, src, i);
  }
}
