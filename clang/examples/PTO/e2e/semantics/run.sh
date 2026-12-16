#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
set -euo pipefail
src=$(cd "$(dirname "$0")" && pwd)
mode=${1:-all}
case "$mode" in all|frontend|device) ;; *) echo 'usage: run.sh [all|frontend|device]' >&2; exit 2;; esac
if [[ $mode != device ]]; then
  "${PTOC:-ptoc}" "$src/guard_cond.cpp" > guard_cond.pto
fi
[[ -s guard_cond.pto ]] || { echo 'missing or empty guard_cond.pto' >&2; exit 1; }
if [[ $mode == frontend ]]; then exit 0; fi
: "${ASCEND_HOME_PATH:?source the CANN environment}"
[[ ${DEVICE:-} =~ ^[0-9]+$ ]] || { echo 'set DEVICE to a numeric A5 device ID' >&2; exit 2; }
flags=(--pto-arch=a5 --enable-insert-sync)
ptoas guard_cond.pto "${flags[@]}" --pto-backend=emitc -o guard_cond.emit.cpp
ptoas guard_cond.pto "${flags[@]}" --pto-backend=vpto --emit-vpto -o guard_cond.vpto
ptoas guard_cond.pto "${flags[@]}" --pto-backend=vpto -o guard_cond.o
bisheng -xcce --cce-aicore-arch=dav-c310-vec -std=c++17 -fPIC -c "$src/launch.cpp" -o launch.o
bisheng -shared --cce-fatobj-link launch.o guard_cond.o -o libguard_cond.so
g++ -std=c++17 "$src/verify.cpp" -I"$ASCEND_HOME_PATH/include" -L. -lguard_cond \
  -L"$ASCEND_HOME_PATH/lib64" -lascendcl -Wl,-rpath,'$ORIGIN' -o verify
timeout 60 ./verify "$DEVICE"
