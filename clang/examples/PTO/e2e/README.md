# End-to-end A5 example: residual = (a + b) - c

Three non-overlapping row-major f32 inputs, one output, runtime height and 64 columns. One worker processes 16 rows at a time. Only the last tile may be partial. At height 19 its row offset is 16 and its active height is 3.

From an empty scratch directory, after loading CANN and the PTOAS 0.79 environment, set the paths and select an available device:

```sh
export PTOC=/path/to/install/bin/ptoc DEVICE=0
bash /path/to/clang/examples/PTO/e2e/run.sh
```

For a split build, run `bash /path/to/e2e/run.sh frontend` with the installed 0.3 plugin and matching Clang, copy `residual.pto` to the device host, then run `DEVICE=0 bash /path/to/e2e/run.sh device` there with the same example sources. The script writes generated files in the current directory. Use a writable executable filesystem and set TMPDIR if system temporary storage is full.

The frontend stage checks the generated IR with `check_ir.py`: three loaded inputs, `tadd` then `tsub` dataflow, runtime row offset, `subi`/`minui` valid rows, the 16-row loop step and dynamic types. A grep for four mnemonics is not accepted as evidence. The same check runs as `tests/test_e2e.py`.

The device stage emits EmitC and VPTO text, builds the VPTO object, links a single-block BiSheng launcher and runs the ACL host check. The host uses binary fractions exactly representable in f32 and compares every result against `(a+b)-c`. It resets the output to a nonzero sentinel before every launch and checks the entire unused region including the prefix and rounded-up suffix. This tests writes, not out-of-bounds reads or throughput.

Validated using Clang 18.1.3, PTOAS 0.79, CANN 9.2.2 and Ascend 950PR. All 11 heights passed: 0, 1, 15, 16, 17, 19, 31, 32, 33, 64 and 65. EmitC output was not executed.
