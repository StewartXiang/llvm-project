// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
extern "C" __global__ [aicore] void softmax(__gm__ const float *, __gm__ float *,
                                          long);

extern "C" void run(const float *input, float *output, long blocks, void *stream) {
  softmax<<<1, nullptr, stream>>>(input, output, blocks);
}
