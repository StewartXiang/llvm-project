# 0.2.0 (0ed8089) → 0.3 review ledger

| ID | Finding | Acceptance criterion |
|---|---|---|
| R1 | Variably modified aliases may execute code | Reject direct and pointer-to-VLA aliases, no partial IR |
| R2 | Implicit cleanup lost | Reject cleanup on tile, constexpr and induction variable |
| R3 | No logical height or partial region | 19×64 over 16×64 capacity, final offset 16 and active height 3; check guards |
| R4 | f32 baked into all aliases | Separate same-shape f16 and f32; reject dtype mismatch, never silently default layout |
| R5 | Fixed arity and ignored transfer mnemonic | Registry drives transfer, unary and binary paths, test negation and subtraction |
| R6 | Host/header/launcher version drift | Check versions before building/loading and run packaged driver regression |
| R7 | Test parser ignores new operations | Reject unexpected operations and check new operand dependencies |

The five R1/R2 negative fixtures all returned success against 0.2.0, reproducing both review findings. The other findings concern extensibility or deployment, not proven miscompiles in the original full-block f32 examples.

## 0.3.0 verification

- R1/R2: `tests/test_safety.py` now checks all five source diagnostics, nonzero exit and empty stdout.
- R3: `tests/positive/tail.cpp` uses a row-offset loop, not a shortened physical step. An intermediate implementation using `set_validshape` generated VPTO text but failed object emission with `builtin.unrealized_conversion_cast` on 0.79. Allocation with loop-local valid dimensions passed all eight row counts, including H=19. This is not general setter support.
- R4: `precision.cpp` checks distinct same-shape f16/f32 views and tile aliases. Mixed precision copy was checked through EmitC and VPTO text only. Column-major input is explicitly rejected; physical layout conversion remains future work.
- R5/R7: `arithmetic.cpp` checks the dependency from unary negation to binary subtraction and device results. Unexpected operations fail the test allowlist. This is a subset checker, not an MLIR parser.
- R6: `tests/verify_driver.sh` exercises installation and mismatched hosts before plugin loading. Numeric version equality is necessary but not sufficient for ABI compatibility.
- Clang 18.1.3: 37 unittest methods and the separate CTest driver suite passed. PTOAS 0.79: 18 positive inputs × two text outputs. CANN 9.2.2 / Ascend 950PR: 38 VPTO checks across 10 fixtures, including the 27 original cases. No performance or out-of-bounds read claim.

## Second review (v0.3.1)

- Packaging: the archive now uses an explicit `/` staging prefix with no top-level directory, matching the README `prefix` instructions. The driver test builds, unpacks and runs the actual TGZ.
- Build identity: configure checks that `CMAKE_CXX_COMPILER` is Clang with the exact LLVM triple, not only the host executable and headers.
- End-to-end frontend evidence: `e2e/check_ir.py` and `tests/test_e2e.py` validate the residual dataflow, row offset, valid-row computation and three-input arithmetic instead of grepping four mnemonics.
- Read-only references: Clang already rejects conflicting deduced `V` arguments. Explicit `add_into<const T>` must also be rejected by the plugin. Read-only forwarding and top-level const parameters are accepted; volatile parameters are not lowered to ordinary SSA arguments.
- Row-mode scope: block-local and constexpr-local tile declarations no longer leak their height or allocations into the loop. Dynamic allocations come from the live loop scope, sorted by declaration id (deterministic IR). Only one row loop per kernel remains allowed.
- Build tree `bin/ptoc` resolves `build/lib/PTO.so` and `build/include`. Driver tests use an isolated CPack output directory so stale archives cannot pass. The residual checker rejects reversed subtraction and use-before-definition.
- Validation: 43 unittest methods and the driver suite passed on Clang 18.1.3. All 20 positive fixtures and residual passed both A5 text backends. Residual alone was rerun on-device for 11 heights; results and output guards matched. The full 38-case device suite was not rerun in this patch.
