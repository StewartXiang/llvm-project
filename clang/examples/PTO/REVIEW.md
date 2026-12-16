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
