// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;

void release(VecTile<float, 1, 256> *);

[[clang::annotate("pto::kernel")]]
void cleanup_tile(float *c, long blocks, const float *a) {
  VecTile<float, 1, 256> x __attribute__((cleanup(release)));
  for (long i = 0; i < blocks; ++i) {
    load(x, a, i);
    store(c, x, i);
  }
}
