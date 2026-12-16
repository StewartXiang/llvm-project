# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
import re
import unittest
from pathlib import Path
from test_frontend import TESTS, compile_fixture, validate_ops


class SecondReview(unittest.TestCase):
    def test_readonly_helper_and_const_params(self):
        p = compile_fixture(TESTS / "positive" / "const_helpers.cpp")
        self.assertEqual(p.returncode, 0, p.stderr)
        validate_ops(p.stdout)
        fn = re.search(r"func\.func\s+@const_params\(([^)]*)\)", p.stdout).group(1)
        self.assertEqual(
            [x.strip() for x in re.findall(r":\s*([^,)]+)", fn)],
            ["!pto.ptr<f32>"] * 3 + ["index", "i1"],
        )
        self.assertRegex(p.stdout, r"pto\.tadd ins\(%\w+, %\w+ : !V0, !V0\) outs\(%\w+ : !V0\)")
        self.assertRegex(p.stdout, r"scf\.if %\w+ \{[^}]*pto\.tstore")
        Path('const_helpers.pto').write_text(p.stdout)

    def test_row_scope_released_before_loop(self):
        p = compile_fixture(TESTS / "positive" / "row_scope.cpp")
        self.assertEqual(p.returncode, 0, p.stderr)
        validate_ops(p.stdout, ("arith.subi", "arith.minui"))
        self.assertIn("!pto.tile_buf<vec, 32x32xf32, valid=?x?>", p.stdout)
        self.assertNotIn("16x64", p.stdout)
        self.assertNotIn("8x64", p.stdout)
        self.assertNotIn("4x64", p.stdout)
        self.assertEqual(p.stdout.count("pto.alloc_tile"), 1)
        self.assertRegex(p.stdout, r"scf\.for %\w+ = %\w+ to %arg2 step %\w+ \{")
        Path('row_scope.pto').write_text(p.stdout)

    def test_const_destination_rejected(self):
        p = compile_fixture(TESTS / "negative" / "const_destination.cpp")
        self.assertEqual(p.returncode, 1)
        self.assertEqual(p.stdout, "")
        self.assertIn("error: PTO: cannot write through a const tile destination", p.stderr)

    def test_volatile_bound_rejected(self):
        p = compile_fixture(TESTS / 'negative' / 'volatile_bound.cpp')
        self.assertEqual(p.returncode, 1)
        self.assertEqual(p.stdout, '')
        self.assertIn('error: PTO: unsupported parameter', p.stderr)


if __name__ == "__main__":
    unittest.main()
