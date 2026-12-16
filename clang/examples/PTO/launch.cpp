// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include <stdint.h>
#ifdef CHAIN_KERNEL
#define vector_add chain
#elif defined(ARITH_KERNEL)
#define vector_add arithmetic
#elif defined(TAIL_KERNEL)
#define vector_add tail
#endif
#ifdef GUARDED
#define EXTRA , bool
#define VALUE , write
#else
#define EXTRA
#define VALUE
#endif
#ifdef COPY_KERNEL
extern "C" __global__ [aicore] void copy(__gm__ float *, int64_t, __gm__ float *);
#else
extern "C" __global__ [aicore] void vector_add(__gm__ float *, __gm__ float *,
                                             __gm__ float *, int64_t EXTRA);
#endif
extern "C" void launch(float *a, float *b, float *c, int64_t n, bool write,
                       void *stream) {
#ifdef COPY_KERNEL
  copy<<<1, nullptr, stream>>>((__gm__ float *)c, n, (__gm__ float *)a);
#else
  vector_add<<<1, nullptr, stream>>>((__gm__ float *)a, (__gm__ float *)b,
                                     (__gm__ float *)c, n VALUE);
#endif
}
