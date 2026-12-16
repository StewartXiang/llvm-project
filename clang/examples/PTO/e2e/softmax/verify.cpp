// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include <acl/acl.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

extern "C" void run(const float *, float *, long, void *);

static void check(aclError rc, const char *operation) {
  if (rc != ACL_SUCCESS) {
    std::fprintf(stderr, "%s: ACL error %d\n", operation, int(rc));
    std::exit(1);
  }
}
#define CHECK(expr) check((expr), #expr)

constexpr int rows = 16, cols = 64, pad = rows * cols;
constexpr int size = 2 * pad + 3 * rows * cols;
constexpr size_t bytes = size * sizeof(float);
constexpr float sentinel = -98765.f;

static float sample(int row, int col) {
  const float x = ((row * 31 + col * 17 + row * col) % 113 - 56) * .125f;
  switch (row % 5) {
  case 0:
    return 10000.f + x;
  case 1:
    return -10000.f + x;
  case 2:
    return 42.f;
  case 3:
    return (col == 0 || col == 63 || col == row) ? 100.f : -100.f;
  default:
    return x;
  }
}

static bool verify(const float *input, const float *out, int blocks) {
  const int count = blocks * rows * cols;
  for (int i = 0; i < size; ++i) {
    if ((i < pad || i >= pad + count) && out[i] != sentinel) {
      std::fprintf(stderr, "blocks=%d guard index=%d got=%g\n", blocks, i - pad,
                   out[i]);
      return false;
    }
  }
  double maxError = 0, maxSumError = 0;
  for (int r = 0; r < blocks * rows; ++r) {
    const float *x = input + pad + r * cols;
    const double peak = *std::max_element(x, x + cols);
    double weights[cols], denom = 0, sum = 0;
    for (int c = 0; c < cols; ++c) {
      weights[c] = std::exp(x[c] - peak);
      denom += weights[c];
    }
    for (int c = 0; c < cols; ++c) {
      const double got = out[pad + r * cols + c];
      const double expected = weights[c] / denom;
      const double error = std::abs(got - expected);
      if (!std::isfinite(got) || got < 0 || got > 1 || error > 1e-5) {
        std::fprintf(stderr, "blocks=%d row=%d col=%d got=%g expected=%g\n",
                     blocks, r, c, got, expected);
        return false;
      }
      maxError = std::max(maxError, error);
      sum += got;
    }
    maxSumError = std::max(maxSumError, std::abs(sum - 1));
    if (maxSumError > 1e-5) {
      std::fprintf(stderr, "blocks=%d row=%d sum=%.12g\n", blocks, r, sum);
      return false;
    }
  }
  std::printf("PASS blocks=%d elements=%d max_abs_error=%g max_row_sum_error=%g "
              "guards=ok\n", blocks, count, maxError, maxSumError);
  return true;
}

int main(int argc, char **argv) {
  if (argc != 2)
    return 2;
  const int device = std::atoi(argv[1]);
  CHECK(aclInit(nullptr));
  CHECK(aclrtSetDevice(device));
  aclrtStream stream;
  CHECK(aclrtCreateStream(&stream));
  std::vector<float> input(size, sentinel), init(size, sentinel), out(size);
  for (int i = 0; i < 3 * rows * cols; ++i)
    input[pad + i] = sample(i / cols, i % cols);
  void *inDev = nullptr, *outDev = nullptr;
  CHECK(aclrtMalloc(&inDev, bytes, ACL_MEM_MALLOC_NORMAL_ONLY));
  CHECK(aclrtMalloc(&outDev, bytes, ACL_MEM_MALLOC_NORMAL_ONLY));
  CHECK(aclrtMemcpy(inDev, bytes, input.data(), bytes, ACL_MEMCPY_HOST_TO_DEVICE));
  bool ok = true;
  for (int blocks : {0, 1, 3}) {
    CHECK(aclrtMemcpy(outDev, bytes, init.data(), bytes, ACL_MEMCPY_HOST_TO_DEVICE));
    run(static_cast<const float *>(inDev) + pad,
        static_cast<float *>(outDev) + pad, blocks, stream);
    CHECK(aclrtSynchronizeStream(stream));
    CHECK(aclrtMemcpy(out.data(), bytes, outDev, bytes, ACL_MEMCPY_DEVICE_TO_HOST));
    if (!verify(input.data(), out.data(), blocks)) {
      ok = false;
      break;
    }
  }
  CHECK(aclrtFree(inDev));
  CHECK(aclrtFree(outDev));
  CHECK(aclrtDestroyStream(stream));
  CHECK(aclrtResetDevice(device));
  CHECK(aclFinalize());
  return ok ? 0 : 1;
}
