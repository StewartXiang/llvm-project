# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
import re
import sys
import unittest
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
        with self.assertRaises(AssertionError):
            check_ir.check(re.sub(r'(pto.tsub ins\()(%\w+), (%\w+)', r'\1\3, \2', ir))
        lines = ir.splitlines()
        a, b = [i for i, l in enumerate(lines) if l.strip().startswith(('pto.tadd ', 'pto.tsub '))]
        lines[a], lines[b] = lines[b], lines[a]
        with self.assertRaisesRegex(AssertionError, 'use before definition'):
            check_ir.check('\n'.join(lines))


if __name__ == "__main__":
    unittest.main()
