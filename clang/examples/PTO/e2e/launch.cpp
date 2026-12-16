// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include <stdint.h>
extern "C" __global__ [aicore] void residual(__gm__ float *, __gm__ float *,
                                           __gm__ float *, __gm__ float *,
                                           int64_t);
extern "C" void run(float *a, float *b, float *c, float *out, int64_t height,
                    void *stream) {
  residual<<<1, nullptr, stream>>>(a, b, c, out, height);
}
