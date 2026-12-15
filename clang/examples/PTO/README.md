# Clang AST to A5 PTO IR: vector-add feasibility example

Standalone, opt-in experiment for LinxISA/llvm-project#199. This is a restricted pattern translator, not a general C++ frontend or a CPU implementation. The lightweight declarations in `tile.h` need no vendor headers. The plugin runs instead of ordinary Clang CodeGen. It does not parse assembly or reconstruct tiles from LLVM IR.

## Reproduce

Tested on Linux x86-64 with Ubuntu Clang 18.1.3, matching LLVM and Clang development headers, and Python 3.12-compatible unittest. Build against the same Clang that loads the plugin. The example is not wired into the monorepo build.

```sh
cd clang/examples/PTO
export CLANG=clang++-18
$CLANG -shared -fPIC $(llvm-config-18 --cxxflags) PTO.cpp -o PTO.so
python3 test.py -v
$CLANG -std=c++20 -fsyntax-only -Xclang -load -Xclang ./PTO.so \
  -Xclang -plugin -Xclang emit-pto vector.cpp > actual.pto
diff -u expected.pto actual.pto
```

Optional host-side checks with PTOAS 0.79 (no device execution):

```sh
set -e
for f in loop.pto guard.pto add_16x64.pto add_32x32.pto; do
  ptoas "$f" --pto-arch=a5 --enable-insert-sync --pto-backend=emitc -o "$f.cpp"
  ptoas "$f" --pto-arch=a5 --enable-insert-sync --pto-backend=vpto --emit-vpto -o "$f.vpto"
done
```

## Contract

* Use the supplied trusted declarations and one annotated top-level void function as in `vector.cpp`. Arguments are two read-only float pointers, one output float pointer, a nonnegative 64-bit long block count and optionally a bool controlling only the store. Assume one worker, non-overlapping contiguous arrays of at least `blocks * Rows * Cols` floats and no index overflow. No partial blocks. No launch ABI is provided.
* Three local equal-shaped f32 VecTiles, static positive dimensions, full validity, row-major layout. The loop visits whole tiles from zero to the block count with unit increment. A block index denotes a row offset of `i * Rows` in a `[blocks * Rows, Cols]` view. Partitioning does not copy data.
* Each pointer is loaded once, in either order, into distinct tiles. One add writes the remaining tile and one optionally guarded store writes output. Single-statement braces and a selected `if constexpr` arm in a forwarding helper are supported. Local constant integers may parameterize shapes. The current translator is still specialized to this contract, not arbitrary control flow, tile types, partial blocks or matmul.

## P0 functional tests

Run `python3 -m unittest -v` after building the plugin. This includes the original regression tests and `test_p0.py`. The latter checks SSA dependencies (including reversed input load order), row stride, loop bounds, conditional writeback and diagnostic locations. V06–V08 must fail compilation without emitting IR. The successful fixtures are `v01.pto`, `v02.pto`, `v03.pto`, `v04.pto`, `v05.pto` and `v05_const.pto`.

On an A5 host with CANN 9.2.2, PTOAS 0.79, g++ and an available device, put those six fresh fixtures beside `check-a5.sh`, `device.cpp`, and `launch.cpp` in a scratch directory. Source the CANN environment and activate the PTOAS environment, then run `DEVICE=<available-id> bash check-a5.sh` (substitute a numeric device ID). The script overwrites its generated files in that directory. It emits both backends, builds VPTO fat objects and launches one block via ACL. The ABI is specific to these fixtures (index as int64_t and optional bool).

V01/V02 use 16×64 and 32×32 f32 tiles. V03/V04/V05 use 1×256. For every fixture test 0, 1 and 3 blocks; for V04 run each with stores both enabled and disabled. The 21 checks compare exact binary fractions against a CPU reference and check unchanged canaries before and after the active area. These checks do not measure throughput, detect out-of-bounds reads or execute the EmitC output.
