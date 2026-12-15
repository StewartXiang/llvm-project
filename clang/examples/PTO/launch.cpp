// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include <stdint.h>
#ifdef GUARDED
#define EXTRA , bool
#define VALUE , write
#else
#define EXTRA
#define VALUE
#endif
extern "C" __global__ [aicore] void vector_add(__gm__ float *, __gm__ float *,
                                             __gm__ float *, int64_t EXTRA);
extern "C" void launch(float *a, float *b, float *c, int64_t n, bool write,
                       void *stream) {
  vector_add<<<1, nullptr, stream>>>((__gm__ float *)a, (__gm__ float *)b,
                                     (__gm__ float *)c, n VALUE);
}
