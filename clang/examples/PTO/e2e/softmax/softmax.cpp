// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "tile.h"
using namespace pto;

[[clang::annotate("pto::kernel")]]
void softmax(const float *input, float *output, long blocks) {
  VecTile<float, 16, 64> x, shifted, weights, result;
  RowValues<16> peak, sum;
  for (long i = 0; i < blocks; ++i) {
    load(x, input, i);
    row_max(peak, x);
    row_sub(shifted, x, peak);
    exp_into(weights, shifted);
    row_sum(sum, weights);
    row_div(result, weights, sum);
    store(output, result, i);
  }
}
