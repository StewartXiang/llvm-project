// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;
using V = VecTile<float, 1, 256>;
template <class T>
void add_forward(const T &src, T &dst, const T &rhs) {
  add_into(dst, src, rhs);
}
[[clang::annotate("pto::kernel")]]
void const_params(const float *const a, const float *const b, float *const c,
                  const long blocks, const bool write) {
  V x, y, out;
  for (long i = 0; i < blocks; ++i) {
    load(x, a, i);
    load(y, b, i);
    add_forward(x, out, y);
    if (write)
      store(c, out, i);
  }
}
