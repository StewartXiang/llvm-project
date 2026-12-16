// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;

namespace other {
template <class V> void add_into(V &, V &, V &);
}

[[clang::annotate("pto::kernel")]]
void vector_add(const float *a, const float *b, float *c, long blocks) {
  VecTile<float, 1, 256> x, y, out;
  for (long i = 0; i < blocks; ++i) {
    load(x, a, i);
    load(y, b, i);
    other::add_into(out, x, y);
    store(c, out, i);
  }
}
