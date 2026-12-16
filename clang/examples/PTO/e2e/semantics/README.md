# Semantic end-to-end fixture: entry guard + comparisons + helper args

`guard_cond.cpp` combines three mechanisms:

```cpp
if (blocks == 0) return;
if (!write) return;
...
load_block(x, a, i);          // helper with pointer and loop-index arguments
if (blocks > 1) add_into(x, x, y);
```

Run from a scratch directory after building/installing the plugin:

```sh
export PTOC=/path/to/install/bin/ptoc DEVICE=0
bash /path/to/e2e/semantics/run.sh
```

`run.sh` generates `guard_cond.pto`, compiles it with PTOAS
(`--pto-arch=a5 --enable-insert-sync`) to EmitC and VPTO text, builds a VPTO
fat object, links a single-block BiSheng launcher, and runs the ACL checker.

The checker uses binary fractions exactly representable in f32 and tests
`blocks ∈ {0, 1, 3} × write ∈ {false, true}`. For `write=false` or `blocks=0`
the entire output must remain `-98765`, including the prefix and suffix guard
regions. Otherwise block 0/1 output is `a`, and with `blocks=3` every block
output is `a+b`; the rounded-up guard region must stay untouched.

Expected device lines:

```text
PASS blocks=0 write=0 guards=ok
PASS blocks=0 write=1 guards=ok
PASS blocks=1 write=0 guards=ok
PASS blocks=1 write=1 guards=ok
PASS blocks=3 write=0 guards=ok
PASS blocks=3 write=1 guards=ok
```

Status: the fixture compiles through the Clang plugin and passes structural IR
tests; PTOAS/A5 execution is pending until `pto238` is reachable again.
