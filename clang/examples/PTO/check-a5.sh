#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
# Run in the directory containing the generated fixtures and test drivers.
set -eu
: "${ASCEND_HOME_PATH:?source CANN set_env.sh first}"
: "${DEVICE:?select an available A5 device}"
for case in tail arithmetic v01 v02 v03 v04 v05 v05_const copy chain; do
  echo "Testing $case"
  flags=(--pto-arch=a5 --enable-insert-sync)
  ptoas "$case.pto" "${flags[@]}" --pto-backend=emitc -o "$case.emit.cpp"
  ptoas "$case.pto" "${flags[@]}" --pto-backend=vpto --emit-vpto -o "$case.vpto"
  ptoas "$case.pto" "${flags[@]}" --pto-backend=vpto -o "$case.o"
  extra=(); guarded=0; width=256
  if [[ $case == v04 ]]; then extra=(-DGUARDED); guarded=1; fi
  if [[ $case == v01 || $case == v02 ]]; then width=1024; fi
  if [[ $case == copy ]]; then extra=(-DCOPY_KERNEL); fi
  if [[ $case == chain ]]; then extra=(-DCHAIN_KERNEL); fi
  if [[ $case == arithmetic ]]; then extra=(-DARITH_KERNEL); fi
  if [[ $case == tail ]]; then extra=(-DTAIL_KERNEL); width=64; fi
  bisheng -xcce --cce-aicore-arch=dav-c310-vec -std=c++17 -fPIC "${extra[@]}" -c launch.cpp -o "$case.launch.o"
  bisheng -shared --cce-fatobj-link "$case.launch.o" "$case.o" -o "lib$case.so"
  g++ -std=c++17 "${extra[@]}" device.cpp -I"$ASCEND_HOME_PATH/include" -L. -l"$case" -L"$ASCEND_HOME_PATH/lib64" -lascendcl -Wl,-rpath,'$ORIGIN' -o "$case.run"
  timeout 60 "./$case.run" "$DEVICE" "$width" "$guarded"
done
