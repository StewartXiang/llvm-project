// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include <stdint.h>
extern "C" __global__ [aicore] void guard_cond(__gm__ float *, __gm__ float *,
                                              __gm__ float *, int64_t, bool);
extern "C" void run(float *a, float *b, float *c, int64_t blocks, bool write,
                    void *stream) {
  guard_cond<<<1, nullptr, stream>>>(a, b, c, blocks, write);
}
