// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
struct Pair {
  VecTile<float, 16, 64> a;
  VecTile<float, 16, 64> b;
};
[[clang::annotate("pto::kernel")]]
void aggregate(const float *a, float *b, long n) {
  Pair p;
  for (long i = 0; i < n; ++i) {
    load(p.a, a, i);
    store(b, p.a, i);
  }
}
