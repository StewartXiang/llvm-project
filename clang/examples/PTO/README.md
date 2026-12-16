# PTO frontend 0.4.1 — Clang plugin for A5 vector kernels

## 0.4.1: multi-semantic coverage and scalar/control-flow mechanisms

See `tests/semantics/README.md` for the 54 fixtures and 75-test frontend suite.
Added since 0.4.0: scalar comparisons (signed/unsigned), `!`/`&&`/`||`, bool
equality, entry return guards, loop continue guards, scalar aliases and computed
expressions, `auto&`/`const auto&` tile aliases, helper pointer/scalar/bool/index
arguments (with const narrowing), constant pointer offsets, additional `long`
scalar kernel parameters, general `for (start; i < end; ++i)` bounds, and pure
scalar ternary `arith.select`. Unsupported constructs are tested fail-closed
(including explicit const/volatile template destinations and protected division
by runtime or `-1` operands). A5 PTOAS/device verification of the newest
fixtures is pending host availability; see `ISSUE199-FINAL.md` and
`tests/semantics/README.md`.

## P1: stable row softmax

See `e2e/softmax/softmax.cpp`. A single worker processes `blocks` full 16×64 f32 tiles; one entire softmax row fits inside the tile. `RowValues<R>` holds one local f32 scalar per row (physical R×8, valid R×1). `row_max` and `row_sum` allocate explicit scratch. `row_sub` and `row_div` expand column zero with `pto.trowexpand` before `tsub` and `tdiv`. Direct block broadcast with the padded reduction output gave incorrect results on the tested 0.79 path. Row operations reject mismatched heights, unsupported element types, direct GM access to RowValues and dynamic-row mode. `mul_into`, `div_into` and `exp_into` also support ordinary same-type tiles.

From a scratch directory run `PTOC=/path/to/install/bin/ptoc DEVICE=0 bash /path/to/e2e/softmax/run.sh` with the CANN and PTOAS environments loaded. Alternatively run `frontend` and `device` separately, transferring `softmax.pto` between them. The device check compares finite inputs with a stable double reference (absolute error and row sum tolerance 1e-5). No partial rows, cross-tile reductions or special NaN/Inf handling are claimed.

The plugin translates a restricted C++20 AST into textual PTO IR. It does not run ordinary host CodeGen. The public API is declaration-only and does not require vendor headers. Use trusted inputs. This is an out-of-tree experiment, not a full C++ compiler or a launch runtime.

## Install or use the binary package

Linux x86-64, tested with Ubuntu Clang 18.1.3. Match the plugin and Clang **build/ABI**, not just the language version. The TGZ is a flat prefix tree containing `bin/ptoc`, `lib/PTO.so`, `include/` and `share/pto/` examples; extract it into an empty directory and set `prefix` to that directory. The launcher resolves paths relative to itself and writes IR to stdout. CTest builds and unpacks the real archive to check this layout.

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

For separately unpacked Clang headers pass `-DCLANG_INCLUDE=/path/to/include`. Before installation run `build/bin/ptoc vector.cpp` or `clang++-18 -std=c++20 -fsyntax-only -Iinclude -Xclang -load -Xclang ./build/lib/PTO.so -Xclang -plugin -Xclang emit-pto vector.cpp`.
The configure step rejects a `CMAKE_CXX_COMPILER` that is not Clang with the same numeric version as `LLVM_CONFIG` and the Clang headers. Build with `-DCMAKE_CXX_COMPILER=clang++-18`.

## Interface and limits

* One top-level `[[clang::annotate("pto::kernel")]]` void definition, ASCII identifier. Arguments in declaration order: float or `_Float16` pointers (`const` for inputs), at least one nonnegative LP64 `long` extent (the first `long` is the tensor extent; additional `long`s are scalar indices) and optional boolean predicates. One worker; contiguous non-overlapping buffers, sufficient capacity, no index overflow. Use the supplied declarations, not user redefinitions of primitives.
* `VecTile<T,R,C>` is a storage handle, not a CPU array. By default, `load(t, base, i)` / `store(base,t,i)` use the current block index: block i starts at row `i*R` in `[blocks*R,C]`. GM and tile dtype must agree. `neg_into(out,x)`, `add_into(out,x,y)` and `sub_into(out,x,y)` require matching types. The kernel must contain a store.
* Optional `[[clang::annotate("pto::rows")]]` on the kernel changes the extent to the logical row count H and the transfer index to a row offset. Declare all same-height handles before one `for(long row=0;row<H;row+=16)` loop (literal step must equal R). Each iteration binds new local storage handles with `min(H-row,R)` valid rows. No cross-iteration state, partial columns or runtime branches outside the row loop. See `tests/positive/tail.cpp`.
* Supported statements: local default-constructed tiles, aliases and scalar aliases/computed expressions, simple integer `constexpr` declarations, `static_assert`, compound blocks, `if constexpr`, runtime `if/else` with bool/comparison/logical conditions, top-level entry return guards, normal-loop top-level `if (cond) continue;` guards, pure scalar `?:`, and `for(long i=start; i<end; ++i)` (row mode keeps `row=0; row<height; row+=R`). Visible void helpers take tile references plus pointer/scalar/bool/index arguments and are expanded at the call site, up to 32 levels; recursion is rejected. Both paths must initialize a tile before a subsequent read. A loop might have zero iterations, so its writes do not establish initialization outside it.
* Unsupported (diagnosed): cleanup attributes, variably modified types, non-row-major layouts, manual addresses, general C++ objects/aggregates, arrays/multi-buffers, member methods, while/break/nested continue, exceptions/throw/new, explicit const/volatile primitive destinations, nested returns, runtime pointer offsets, division by runtime/`-1` values in scalar expressions, and arbitrary casts. Target-specific shape, alignment, alias and hardware constraints still apply. PTOAS acceptance does not imply numerical correctness or performance.

## Where to extend

| Component | Responsibility |
|---|---|
| `include/pto/Tile.h`, `Operations.h` | User-facing type and annotated primitive declarations; `include/tile.h` is the umbrella header |
| `lib/PTOFrontendAction.cpp`, `Kernel.cpp` | Plugin registration, entry discovery, signature and tile type checks, diagnostics |
| `lib/ExprLowering.cpp`, `Lowering.h` | Binding by declaration identity, definite initialization and scope joins |
| `lib/StmtLowering.cpp` | Recursive structured control flow, lexical scopes and declarations |
| `lib/Operations.def`, `CallLowering.cpp` | Operation registry, operand checks, helper expansion |
| `lib/PTOIRBuilder.*` | Text backend with typed handles, SSA names, type aliases, views and region emission |

To add a same-type elementwise primitive, add fixtures, declare the annotated interface in `Operations.h`, then register its form, arity, annotation, qualified name and mnemonic in `Operations.def`. See the Unary/2 negation and Binary/3 subtraction entries. The first tile is written, remaining tiles are read. Other effects require a separate lowering rule. Update the test allowlist and verify both A5 paths. The generated driver rejects numeric version mismatches before loading the module; this does not guarantee ABI compatibility across distributions.

## Tests

CTest runs `tests/test_frontend.py` on separate positive and negative C++ sources. Positive outputs are saved as `build/<stem>.pto`. The test follows data flow, types and regions instead of pinning SSA names. Negative cases require failure, a source diagnostic and no partial IR.

Run the multi-semantic suite separately with
`PTO_PLUGIN=$PWD/build/lib/PTO.so CLANG=clang++-18 python3 -m unittest discover -s tests -p test_semantics.py -v`.
`tests/semantics/run_a5.sh <outdir>` generates all positive semantic fixtures and,
when `ptoas` is on PATH, compiles each through both A5 backends.

For host-side checks on **all** positive fixtures with PTOAS 0.79:

```sh
set -e
for src in tests/positive/*.cpp; do
  f=build/$(basename "$src" .cpp).pto
  ptoas "$f" --pto-arch=a5 --enable-insert-sync --pto-backend=emitc -o "$f.cpp"
  ptoas "$f" --pto-arch=a5 --enable-insert-sync --pto-backend=vpto --emit-vpto -o "$f.vpto"
done
```

For optional device tests on Ascend 950PR, source CANN 9.2.2 and activate PTOAS 0.79. Copy `check-a5.sh`, `launch.cpp`, `device.cpp` and the ten generated fixtures (`v01`–`v05`, `v05_const`, `copy`, `chain`, `arithmetic`, `tail`) to a scratch directory. Run `DEVICE=0 bash check-a5.sh` there, selecting an available device. This builds VPTO fat objects, links with BiSheng and compares outputs and canaries against a CPU reference for 0, 1 and 3 blocks, plus disabled stores for V04. For tail the logged count denotes rows (0,1,15,16,17,19,32,33). Only these fixture ABIs are supported by this harness. It does not execute EmitC output or check out-of-bounds reads.
