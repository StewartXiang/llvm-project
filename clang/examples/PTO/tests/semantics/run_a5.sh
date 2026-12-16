#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
# Compile all positive semantic fixtures through the A5 PTOAS backends.
# Usage: run_a5.sh <scratch-dir> [ptoas-command]
# If ptoas is unavailable only the frontend stage runs.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
out=${1:?usage: run_a5.sh <scratch-dir> [ptoas]}
ptoas=${2:-ptoas}
ptoc=${PTOC:-$root/build/bin/ptoc}
mkdir -p "$out"
cd "$out"
for src in "$here"/positive/*.cpp "$root"/tests/positive/*.cpp; do
  base=$(basename "$src" .cpp)
  "$ptoc" "$src" > "$base.pto"
  grep -q 'pto.target_arch = "a5"' "$base.pto"
  echo "FRONTEND PASS $base"
done
if ! command -v "$ptoas" >/dev/null; then
  echo "PTOAS unavailable; frontend stage complete"
  exit 0
fi
flags=(--pto-arch=a5 --enable-insert-sync)
for pto in *.pto; do
  "$ptoas" "$pto" "${flags[@]}" --pto-backend=emitc -o "$pto.emit.cpp"
  "$ptoas" "$pto" "${flags[@]}" --pto-backend=vpto --emit-vpto -o "$pto.vpto"
  echo "A5 PASS $pto"
done
