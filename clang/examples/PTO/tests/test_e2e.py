# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
import sys
import unittest
from pathlib import Path
from test_frontend import TESTS, compile_fixture

sys.path.insert(0, str(TESTS.parent / "e2e"))
import check_ir


class ResidualE2E(unittest.TestCase):
    def test_generated_ir_structure(self):
        result = compile_fixture(TESTS.parent / "e2e" / "residual.cpp")
        self.assertEqual(result.returncode, 0, result.stderr)
        check_ir.check(result.stdout)
        ids = [int(line.split("%t", 1)[1].split()[0])
               for line in result.stdout.splitlines() if "pto.alloc_tile" in line]
        self.assertEqual(ids, sorted(ids), "tile allocation order must follow declarations")

    def test_check_rejects_wrong_operands(self):
        result = compile_fixture(TESTS.parent / "e2e" / "residual.cpp")
        self.assertEqual(result.returncode, 0, result.stderr)
        ir = result.stdout
        with self.assertRaises(AssertionError):
            check_ir.check(ir.replace("pto.tsub ins(", "pto.tadd ins("))
        with self.assertRaises(AssertionError):
            check_ir.check(ir.replace("valid_row =", "unused_row ="))


if __name__ == "__main__":
    unittest.main()
