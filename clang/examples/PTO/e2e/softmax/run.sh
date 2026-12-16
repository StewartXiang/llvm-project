#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
set -euo pipefail
src=$(cd "$(dirname "$0")" && pwd)
mode=${1:-all}
case "$mode" in all|frontend|device) ;; *) echo 'usage: run.sh [all|frontend|device]' >&2; exit 2;; esac
if [[ $mode != device ]]; then
  "${PTOC:-ptoc}" "$src/softmax.cpp" > softmax.pto
fi
[[ -s softmax.pto ]] || { echo 'missing or empty softmax.pto' >&2; exit 1; }
if [[ $mode == frontend ]]; then exit 0; fi
: "${ASCEND_HOME_PATH:?source the CANN environment}"
[[ ${DEVICE:-} =~ ^[0-9]+$ ]] || { echo 'set DEVICE to a numeric A5 device ID' >&2; exit 2; }
flags=(--pto-arch=a5 --enable-insert-sync)
ptoas softmax.pto "${flags[@]}" --pto-backend=emitc -o softmax.emit.cpp
ptoas softmax.pto "${flags[@]}" --pto-backend=vpto --emit-vpto -o softmax.vpto
ptoas softmax.pto "${flags[@]}" --pto-backend=vpto -o softmax.o
bisheng -xcce --cce-aicore-arch=dav-c310-vec -std=c++17 -fPIC -c "$src/launch.cpp" -o launch.o
bisheng -shared --cce-fatobj-link launch.o softmax.o -o libsoftmax.so
g++ -std=c++17 "$src/verify.cpp" -I"$ASCEND_HOME_PATH/include" -L. -lsoftmax \
  -L"$ASCEND_HOME_PATH/lib64" -lascendcl -Wl,-rpath,'$ORIGIN' -o verify
timeout 60 ./verify "$DEVICE"
