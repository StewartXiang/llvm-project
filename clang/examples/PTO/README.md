# PTO frontend 0.2 — Clang plugin for A5 vector kernels

The plugin translates a restricted C++20 AST into textual PTO IR. It does not run ordinary host CodeGen. The public API is declaration-only and does not require vendor headers. Use trusted inputs. This is an out-of-tree experiment, not a full C++ compiler or a launch runtime.

## Install or use the binary package

Linux x86-64, tested with Ubuntu Clang 18.1.3. Match the plugin and Clang **build/ABI**, not just the language version. The TGZ contains `bin/ptoc`, `lib/PTO.so`, `include/` and `share/pto/` examples; extract it and set `prefix` to the extracted directory. The launcher resolves paths relative to itself and writes IR to stdout.

```sh
export CLANG=clang++-18
"$prefix/bin/ptoc" "$prefix/share/pto/vector.cpp" > vector.pto
diff -u "$prefix/share/pto/expected.pto" vector.pto
ptoas vector.pto --pto-arch=a5 --enable-insert-sync --pto-backend=vpto --emit-vpto -o vector.vpto
```

## Build from source

Use matching Clang/LLVM development headers (`libclang-18-dev`, `llvm-18-dev`), Python 3, Ninja and CMake 3.20+. Use a Clang executable exporting its plugin symbols. No additional LLVM copy is linked into the module.

```sh
cmake -S . -B build -G Ninja -DCMAKE_CXX_COMPILER=clang++-18 \
  -DLLVM_CONFIG=llvm-config-18 -DCMAKE_BUILD_TYPE=Release
cmake --build build -j4
ctest --test-dir build -V
prefix="$PWD/install"
cmake --install build --prefix "$prefix"
cmake --build build --target package
```

For separately unpacked Clang headers pass `-DCLANG_INCLUDE=/path/to/include`. For direct use: `clang++-18 -std=c++20 -fsyntax-only -Iinclude -Xclang -load -Xclang ./build/PTO.so -Xclang -plugin -Xclang emit-pto vector.cpp`.

## Interface and limits

* One top-level `[[clang::annotate("pto::kernel")]]` void definition, ASCII identifier. Arguments in declaration order: float pointers (`const` for inputs), exactly one nonnegative LP64 `long` block count and optional boolean predicates. One worker; contiguous non-overlapping buffers, full tiles, sufficient capacity, no index overflow. Assume the supplied declarations, not user redefinitions of primitives.
* `VecTile<float,R,C>` is a storage handle, not a CPU array. There is no fixed tile count or global shape. `load(t, base, i)` / `store(base,t,i)` use the current induction variable: block i starts at row `i*R` in `[blocks*R,C]`. Each pointer/shape pair has its own view. `add_into(out,x,y)` requires equal shapes. Loads, adds and stores may repeat. The kernel must contain a store.
* Supported statements: local default-constructed tiles, aliases, simple integer constexpr declarations, static assertions, compound blocks, `if constexpr`, bool-parameter `if/else`, and `for(long i=0;i<count;++i)`. Visible void helpers take tile lvalue references and are expanded at the call site, up to 32 levels; recursion is rejected. Both paths must initialize a tile before a subsequent read. A loop might have zero iterations, so its writes do not establish initialization outside it.
* Unsupported: arbitrary expressions, manual addresses, partial tiles, dynamic valid extents, general C++ objects, by-value tile returns, other dtypes and matrix operations. Target-specific shape, alignment, alias and hardware constraints still apply. PTOAS acceptance does not imply numerical correctness or performance.

## Where to extend

| Component | Responsibility |
|---|---|
| `include/pto/Tile.h`, `Operations.h` | User-facing type and annotated primitive declarations; `include/tile.h` is the umbrella header |
| `lib/PTOFrontendAction.cpp`, `Kernel.cpp` | Plugin registration, entry discovery, signature and tile type checks, diagnostics |
| `lib/ExprLowering.cpp`, `Lowering.h` | Binding by declaration identity, definite initialization and scope joins |
| `lib/StmtLowering.cpp` | Recursive structured control flow, lexical scopes and declarations |
| `lib/Operations.def`, `CallLowering.cpp` | Operation registry, operand checks, helper expansion |
| `lib/PTOIRBuilder.*` | Text backend with typed handles, SSA names, type aliases, views and region emission |

To add a same-shape binary primitive, first add an independent positive and negative fixture, then declare its annotated three-reference interface in `Operations.h` and register `PTO_OP(Binary, "pto.sub", "pto::sub_into", "pto.tsub")` in `Operations.def`. The binary handler and printer are shared. A different signature or side-effect contract requires a new lowering rule, not just another mnemonic. Check the target ODS and run both PTOAS paths before claiming support.

## Tests

CTest runs `tests/test_frontend.py` on separate positive and negative C++ sources. Positive outputs are saved as `build/<stem>.pto`. The test follows data flow, types and regions instead of pinning SSA names. Negative cases require failure, a source diagnostic and no partial IR.

For host-side checks on **all** positive fixtures with PTOAS 0.79:

```sh
set -e
for src in tests/positive/*.cpp; do
  f=build/$(basename "$src" .cpp).pto
  ptoas "$f" --pto-arch=a5 --enable-insert-sync --pto-backend=emitc -o "$f.cpp"
  ptoas "$f" --pto-arch=a5 --enable-insert-sync --pto-backend=vpto --emit-vpto -o "$f.vpto"
done
```

For optional device tests on Ascend 950PR, source CANN 9.2.2 and activate PTOAS 0.79. Copy `check-a5.sh`, `launch.cpp`, `device.cpp` and the eight generated fixtures (`v01`–`v05`, `v05_const`, `copy`, `chain`) to a scratch directory. Run `DEVICE=0 bash check-a5.sh` there, selecting an available device. This builds VPTO fat objects, links with BiSheng and compares outputs and canaries against a CPU reference for 0, 1 and 3 blocks, plus disabled stores for V04. Only these fixture ABIs are supported by this harness. It does not execute EmitC output or check out-of-bounds reads.
