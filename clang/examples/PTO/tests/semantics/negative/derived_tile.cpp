// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
struct MyTile : VecTile<float, 16, 64> {};
[[clang::annotate("pto::kernel")]]
void derived_tile(const float *a, float *b, long n) {
  MyTile x;
  for (long i = 0; i < n; ++i) {
    load(x, a, i);
    store(b, x, i);
  }
}
