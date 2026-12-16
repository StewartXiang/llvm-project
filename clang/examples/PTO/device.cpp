// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include <acl/acl.h>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

extern "C" void launch(float *, float *, float *, int64_t, bool, void *);
#define CHECK(expr)                                                            \
  do {                                                                         \
    auto rc = (expr);                                                          \
    if (rc != ACL_SUCCESS) {                                                   \
      std::fprintf(stderr, "%s: %d\n", #expr, int(rc));                        \
      return 1;                                                                \
    }                                                                          \
  } while (0)

int main(int argc, char **argv) {
  if (argc != 4)
    return 2;
  int device = std::atoi(argv[1]), width = std::atoi(argv[2]);
  bool guarded = std::atoi(argv[3]);
  if (width != 256 && width != 1024 && width != 64)
    return 2;
  CHECK(aclInit(nullptr));
  CHECK(aclrtSetDevice(device));
  aclrtStream stream;
  CHECK(aclrtCreateStream(&stream));
  constexpr int pad = 128;
#ifdef TAIL_KERNEL
  const int counts[] = {0, 1, 15, 16, 17, 19, 32, 33};
  // Include the rounded-up region in the output canary check.
  int length = 48 * width + 2 * pad;
#else
  const int counts[] = {0, 1, 3};
  int length = 4 * width + 2 * pad;
#endif
  size_t bytes = length * sizeof(float);
  std::vector<float> a(length), b(length), got(length),
      initial(length, -98765.f);
  for (int i = 0; i < length; ++i) {
    a[i] = (i - 1000) * 0.25f;
    b[i] = (i % 37 - 10) * 0.125f;
  }
  float *buf[3];
  for (auto &p : buf) {
    void *raw = nullptr;
    CHECK(aclrtMalloc(&raw, bytes, ACL_MEM_MALLOC_NORMAL_ONLY));
    p = static_cast<float *>(raw);
  }
  CHECK(aclrtMemcpy(buf[0], bytes, a.data(), bytes, ACL_MEMCPY_HOST_TO_DEVICE));
  CHECK(aclrtMemcpy(buf[1], bytes, b.data(), bytes, ACL_MEMCPY_HOST_TO_DEVICE));
  for (int blocks : counts) {
    for (bool write : {false, true}) {
      if (!guarded && !write)
        continue;
      CHECK(aclrtMemcpy(buf[2], bytes, initial.data(), bytes,
                        ACL_MEMCPY_HOST_TO_DEVICE));
      launch(buf[0] + pad, buf[1] + pad, buf[2] + pad, blocks, write, stream);
      CHECK(aclrtSynchronizeStream(stream));
      CHECK(aclrtMemcpy(got.data(), bytes, buf[2], bytes,
                        ACL_MEMCPY_DEVICE_TO_HOST));
      for (int i = 0; i < length; ++i) {
        float want = initial[i];
        if (write && i >= pad && i < pad + blocks * width) {
#ifdef COPY_KERNEL
          want = a[i];
#elif defined(CHAIN_KERNEL)
          want = (a[i] + b[i]) + a[i];
#elif defined(ARITH_KERNEL)
          want = -a[i] - b[i];
#else
          want = a[i] + b[i];
#endif
        }
        if (got[i] != want) {
          std::fprintf(stderr, "blocks=%d write=%d at %d: got %g expected %g\n",
                       blocks, write, i, got[i], want);
          return 1;
        }
      }
      std::printf("PASS blocks=%d write=%d\n", blocks, write);
    }
  }
  for (auto p : buf)
    CHECK(aclrtFree(p));
  CHECK(aclrtDestroyStream(stream));
  CHECK(aclrtResetDevice(device));
  CHECK(aclFinalize());
}
