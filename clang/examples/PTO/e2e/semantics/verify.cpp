// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include <acl/acl.h>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

extern "C" void run(float *, float *, float *, int64_t, bool, void *);

static void check(aclError rc, const char *operation) {
  if (rc != ACL_SUCCESS) {
    std::fprintf(stderr, "%s: ACL error %d\n", operation, int(rc));
    std::exit(1);
  }
}
#define CHECK(expr) check((expr), #expr)

constexpr int rows = 16, cols = 64, blocks = 3, pad = 128;
constexpr int count = blocks * rows * cols;
constexpr int size = count + 2 * pad;
constexpr size_t bytes = size * sizeof(float);
constexpr float sentinel = -98765.f;

int main(int argc, char **argv) {
  if (argc != 2)
    return 2;
  const int device = std::atoi(argv[1]);
  CHECK(aclInit(nullptr));
  CHECK(aclrtSetDevice(device));
  aclrtStream stream;
  CHECK(aclrtCreateStream(&stream));
  std::vector<float> a(size), b(size), init(size, sentinel), out(size);
  for (int i = 0; i < size; ++i) {
    a[i] = (i - 700) * .125f;
    b[i] = (i % 41 - 12) * .25f;
  }
  float *dev[3];
  for (auto &p : dev) {
    void *raw = nullptr;
    CHECK(aclrtMalloc(&raw, bytes, ACL_MEM_MALLOC_NORMAL_ONLY));
    p = static_cast<float *>(raw);
  }
  CHECK(aclrtMemcpy(dev[0], bytes, a.data(), bytes, ACL_MEMCPY_HOST_TO_DEVICE));
  CHECK(aclrtMemcpy(dev[1], bytes, b.data(), bytes, ACL_MEMCPY_HOST_TO_DEVICE));
  for (int n : {0, 1, 3}) {
    for (bool write : {false, true}) {
      CHECK(aclrtMemcpy(dev[2], bytes, init.data(), bytes,
                        ACL_MEMCPY_HOST_TO_DEVICE));
      run(dev[0] + pad, dev[1] + pad, dev[2] + pad, n, write, stream);
      CHECK(aclrtSynchronizeStream(stream));
      CHECK(aclrtMemcpy(out.data(), bytes, dev[2], bytes,
                        ACL_MEMCPY_DEVICE_TO_HOST));
      for (int i = 0; i < size; ++i) {
        const int rel = i - pad;
        const bool active = write && n > 0 && rel >= 0 && rel < n * rows * cols;
        float want = sentinel;
        if (active)
          want = n > 1 ? a[i] + b[i] : a[i];
        if (out[i] != want) {
          std::fprintf(stderr, "blocks=%d write=%d at=%d got=%g want=%g\n", n,
                       int(write), rel, out[i], want);
          return 1;
        }
      }
      std::printf("PASS blocks=%d write=%d guards=ok\n", n, int(write));
    }
  }
  for (auto *p : dev)
    CHECK(aclrtFree(p));
  CHECK(aclrtDestroyStream(stream));
  CHECK(aclrtResetDevice(device));
  CHECK(aclFinalize());
  return 0;
}
