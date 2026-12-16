// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include <acl/acl.h>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

extern "C" void run(float *, float *, float *, float *, int64_t, void *);

static void check(aclError rc, const char *operation) {
  if (rc != ACL_SUCCESS) {
    std::fprintf(stderr, "%s: ACL error %d\n", operation, int(rc));
    std::exit(1);
  }
}
#define CHECK(expr) check((expr), #expr)

int main(int argc, char **argv) {
  if (argc != 2)
    return 2;
  const int device = std::atoi(argv[1]);
  CHECK(aclInit(nullptr));
  CHECK(aclrtSetDevice(device));
  aclrtStream stream;
  CHECK(aclrtCreateStream(&stream));
  constexpr int pad = 128, cols = 64, size = 2 * pad + 80 * cols;
  constexpr size_t bytes = size * sizeof(float);
  constexpr float sentinel = -98765.f;
  std::vector<float> a(size), b(size), c(size), init(size, sentinel), out(size);
  for (int i = 0; i < size; ++i) {
    a[i] = (i - 2600) * .25f;
    b[i] = (i % 43 - 12) * .125f;
    c[i] = (i % 71 + 3) * .0625f;
  }
  float *buf[4];
  for (auto &p : buf) {
    void *raw = nullptr;
    CHECK(aclrtMalloc(&raw, bytes, ACL_MEM_MALLOC_NORMAL_ONLY));
    p = static_cast<float *>(raw);
  }
  const float *src[] = {a.data(), b.data(), c.data()};
  for (int j = 0; j < 3; ++j)
    CHECK(aclrtMemcpy(buf[j], bytes, src[j], bytes, ACL_MEMCPY_HOST_TO_DEVICE));
  for (int h : {0, 1, 15, 16, 17, 19, 31, 32, 33, 64, 65}) {
    CHECK(aclrtMemcpy(buf[3], bytes, init.data(), bytes,
                      ACL_MEMCPY_HOST_TO_DEVICE));
    run(buf[0] + pad, buf[1] + pad, buf[2] + pad, buf[3] + pad, h, stream);
    CHECK(aclrtSynchronizeStream(stream));
    CHECK(aclrtMemcpy(out.data(), bytes, buf[3], bytes,
                      ACL_MEMCPY_DEVICE_TO_HOST));
    for (int i = 0; i < size; ++i) {
      bool active = i >= pad && i < pad + h * cols;
      float expected = active ? (a[i] + b[i]) - c[i] : sentinel;
      if (out[i] != expected) {
        std::fprintf(stderr, "height=%d index=%d %s got=%g expected=%g\n", h,
                     i - pad, active ? "value" : "guard", out[i], expected);
        return 1;
      }
    }
    std::printf("PASS height=%d elements=%d guards=ok\n", h, h * cols);
  }
  for (auto *p : buf)
    CHECK(aclrtFree(p));
  CHECK(aclrtDestroyStream(stream));
  CHECK(aclrtResetDevice(device));
  CHECK(aclFinalize());
}
