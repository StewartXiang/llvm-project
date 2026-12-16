# Multi-semantic C++ coverage

This directory holds fixtures for the C++ language and Tile semantics that the
prototype recognizes or deliberately rejects. `tests/test_semantics.py` checks
generated IR structure (SSA dataflow, condition polarity, region nesting), not
just exit status.

Run with the built plugin:

```sh
cd clang/examples/PTO
PTO_PLUGIN=$PWD/build/lib/PTO.so CLANG=clang++-18 \
  python3 -m unittest discover -s tests -p test_semantics.py -v
```

## Recognized semantics and the mechanism added

| Semantic area | Fixture | Mechanism |
|---|---|---|
| Type alias of a Tile specialization | `positive/alias.cpp` | canonical record lookup; no extra allocation |
| `constexpr` dimensions and `static_assert` | `positive/constexpr_static.cpp` | Clang constant evaluation |
| `if constexpr` discarded branch | `positive/if_constexpr_keep.cpp` | only the selected statement is lowered |
| Scalar comparisons, `!`, `&&`, `||` | `positive/conditions.cpp` | `arith.cmpi`, `arith.xori`, `arith.andi`, `arith.ori` |
| Entry `if (cond) return;` | `positive/entry_guard.cpp` | remainder wrapped in `scf.if (not cond)` |
| `long`/`bool` parameter aliases | `positive/scalar_alias.cpp` | alias binds to kernel argument index/SSA |
| Computed scalar locals | `positive/scalar_expr.cpp` | `arith` index values / `i1` values bound lexically |
| Tile `auto &` and `const auto &` | `positive/auto_ref.cpp` | alias to the same Tile, const alias tracked read-only |
| Helper pointer/scalar/index args | `positive/helper_args.cpp` | inline expansion binds kernel args and loop index |
| Extra `long` scalar kernel params | `positive/range_loop.cpp` | first `long` is extent, later ones are index scalars |
| General runtime loop bounds | `positive/derived_bound.cpp` | `scf.for` start/end from lowered index expressions |
| Constant pointer offset | `positive/pointer_offset.cpp` | `pto.addptr` before view creation |
| Both branches initialize one Tile | `positive/else_init.cpp` | existing definite-initialization merge |
| Unsigned constants and unsigned comparisons | `positive/unsigned_cmp.cpp` | `arith.constant` zero-extends, `arith.cmpi ugt/ult` |
| Helper `float*` to `const float*` narrowing | `positive/helper_const_narrow.cpp` | pointer argument keeps effective read-only form |
| Helper scalar/bool parameters from computed values | `positive/helper_scalar_expr.cpp` | inline binds index and `i1` SSA into helper scope |
| Ternary over pure scalar expressions | `positive/ternary.cpp` | `arith.select` for index and `i1` values |
| Boolean equality/inequality | `positive/bool_compare.cpp` | promoted bool comparison via `arith.xori` |
| Two helper specializations of different shapes | `positive/helper_two_shapes.cpp` | distinct Tile types/allocations remain |
| Namespace alias to `pto` | `positive/namespace_alias.cpp` | canonical qualified names resolve same primitives |
| Shadowed Tile in inner block | `positive/block_shadow.cpp` | declaration identity keeps inner/outer tiles separate |
| Local `constexpr` dims/branch | `positive/constexpr_local.cpp` | constant folding and discarded branch skip |
| Pointer offset passed into a helper | `positive/helper_pointer_offset.cpp` | helper receives `pto.addptr` SSA with effective read-only form |
| Loop bound via constant division | `positive/const_divisor.cpp` | `arith.divsi` allowed only with nonzero constant divisor |
| Braced entry return guard | `positive/guard_braced.cpp` | single-return block normalized to entry guard |
| Loop `continue` guard at body top level | `positive/continue_guard.cpp` | `if (cond) continue;` wraps remaining loop body in `scf.if (!cond)` (normal loops only) |
| Trailing pure `if (cond) continue;` | `positive/trailing_continue.cpp` | condition is still lowered/validated (no observable side effect) |

Existing P0/P1 fixtures (`tests/positive`, `tests/negative`, `e2e/`) cover the
earlier Tile shape/dtype/valid-row/reduction/broadcast semantics.

## Rejected by design (tested in `test_semantics.py`)

| Case | Fixture | Diagnostic |
|---|---|---|
| `return` inside a loop | `negative/return_in_loop.cpp` | only a top-level entry guard is supported |
| Unsupported call in the selected `if constexpr` branch | `negative/selected_branch.cpp` | unsupported declaration |
| Writing through `const auto &` via explicit template args | `negative/const_auto_write.cpp` | cannot write through a const tile destination |
| Scalar alias of the wrong kernel parameter kind | `negative/scalar_mismatch.cpp` | unsupported scalar declaration |
| Integer truthiness condition (`if (n)`) | `negative/unsupported_cond.cpp` | unsupported condition |
| Runtime pointer arithmetic (`a + n`) | `negative/pointer_runtime_offset.cpp` | unsupported transfer |
| Entry guard in row mode | `negative/rowmode_guard.cpp` | row mode only supports runtime branches inside the loop |
| Helper const pointer parameter used as a store destination | `negative/helper_const_store.cpp` | unsupported transfer |
| `while` | `negative/while_loop.cpp` | unsupported statement |
| `break` / `continue` | `negative/break_loop.cpp`, `negative/continue_loop.cpp` | unsupported statement |
| Tile arrays | `negative/array_tile.cpp` | unsupported declaration |
| Derived Tile class | `negative/derived_tile.cpp` | unsupported declaration |
| `throw` / `new` | `negative/throw_expr.cpp`, `negative/new_expr.cpp` | unsupported statement / declaration |
| Failing `static_assert`, `auto` by-value Tile copy | `negative/static_assert_fail.cpp`, `negative/auto_by_value.cpp` | rejected by Clang before plugin IR |
| Explicit template args making primitive destination const/volatile | `negative/explicit_const_load.cpp`, `negative/explicit_const_store.cpp`, `negative/explicit_volatile.cpp` | rejected by instantiated parameter type check |
| Division/remainder by a runtime operand inside protected `&&`/`?:` | `negative/protected_div.cpp`, `negative/ternary_div.cpp` | rejected: denominator must be a nonzero constant |
| Entry guard inside a nested block | `negative/nested_block_guard.cpp` | only top-level entry guard accepted |
| Nested `continue` inside an inner block/if | `negative/continue_loop.cpp` | only direct loop-body `if (cond) continue;` accepted |
| Non-void helper or user aggregate | `negative/nonvoid_helper.cpp`, `negative/aggregate.cpp` | rejected by call/declaration checks |
| Trailing continue whose condition has a side-effecting call | `negative/trailing_continue_effect.cpp` | condition validated before tail skip |
| Signed division/remainder by `-1` after guarded runtime numerator | `negative/div_neg_one.cpp` | rejected to avoid INT64_MIN/-1 overflow UB |

## Known boundaries

- Runtime loop syntax is `for (long i = start; i < end; ++i)` only; `<=`,
  `i += k`, runtime pointer offsets, `while`, `break` and `continue` are rejected.
- First `long` kernel parameter is the extent used by implicit tensor views;
  later `long` parameters are scalar indices. Loop bounds and offsets must stay
  inside that extent (checked by the user contract, not proven statically).
- `&&`/`||` conditions are lowered eagerly; operands are restricted to pure
  scalar expressions, and division/remainder requires a compile-time nonzero
  divisor other than `-1`, so observable short-circuit traps/side effects are rejected.
- Primitive template arguments are checked after substitution: the destination
  of `load/add_into/.../store` cannot become const or volatile through explicit
  template arguments.
- `auto` by value, member functions, arrays/multi-buffers, user aggregates,
  explicit view/slice construction, arbitrary casts, exceptions and heap
  allocation remain unsupported and fail closed.
