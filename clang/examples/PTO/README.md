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
* The recognized sequence is load input 0, load input 1, add into the remaining tile, store to output (optionally guarded). The helper may forward three references through one direct call. Parameter bindings preserve object identity and argument order. `test.py` compares direct and helper IR, varies shapes and operand order and checks rejection cases. Unsupported patterns are outside this prototype, including arbitrary helper bodies, by-value Tile returns, dynamic valid extents, general loops, user-defined storage and matmul. Do not use it to compile arbitrary or untrusted C++.
* `expected.pto` is the generated helper example saved for inspection. Passing IR generation and PTOAS emission does not demonstrate numerical equivalence, synchronization safety on hardware or speed. Future device tests should check counts 0, 1 and 3, disabled stores and surrounding guard data.
