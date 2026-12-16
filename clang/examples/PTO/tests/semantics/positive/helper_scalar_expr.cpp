// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
template <class V>
void touch(long m, V &x, const float *a, long i) {
  load(x, a, i);
  if (m > 0) {
    add_into(x, x, x);
  }
}
template <class V>
void save(bool flag, V &x, float *b, long i) {
  if (flag) {
    store(b, x, i);
  }
}
[[clang::annotate("pto::kernel")]]
void helper_scalar_expr(const float *a, float *b, long n) {
  VecTile<float, 16, 64> x;
  const long m = n - 1;
  for (long i = 0; i < n; ++i) {
    touch(m, x, a, i);
    save(n > 1, x, b, i);
  }
}
