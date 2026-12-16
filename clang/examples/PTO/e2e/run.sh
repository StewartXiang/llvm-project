#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
set -euo pipefail
src=$(cd "$(dirname "$0")" && pwd)
mode=${1:-all}
case "$mode" in all|frontend|device) ;; *) echo 'usage: run.sh [all|frontend|device]' >&2; exit 2;; esac
if [[ $mode != device ]]; then
  "${PTOC:-ptoc}" "$src/residual.cpp" > residual.pto
  for op in tload tadd tsub tstore; do
    grep -q "pto\.$op " residual.pto
  done
fi
if [[ $mode == frontend ]]; then exit 0; fi
: "${ASCEND_HOME_PATH:?source the CANN environment}"
[[ ${DEVICE:-} =~ ^[0-9]+$ ]] || { echo 'set DEVICE to a numeric A5 device ID' >&2; exit 2; }
flags=(--pto-arch=a5 --enable-insert-sync)
ptoas residual.pto "${flags[@]}" --pto-backend=emitc -o residual.emit.cpp
ptoas residual.pto "${flags[@]}" --pto-backend=vpto --emit-vpto -o residual.vpto
ptoas residual.pto "${flags[@]}" --pto-backend=vpto -o residual.o
bisheng -xcce --cce-aicore-arch=dav-c310-vec -std=c++17 -fPIC -c "$src/launch.cpp" -o launch.o
bisheng -shared --cce-fatobj-link launch.o residual.o -o libresidual.so
g++ -std=c++17 "$src/verify.cpp" -I"$ASCEND_HOME_PATH/include" -L. -lresidual \
  -L"$ASCEND_HOME_PATH/lib64" -lascendcl -Wl,-rpath,'$ORIGIN' -o verify
timeout 60 ./verify "$DEVICE"
