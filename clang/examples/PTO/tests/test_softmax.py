# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
from pathlib import Path
import re
import unittest
from test_frontend import TESTS, ROOT, SSA, compile_fixture, validate_ops


class Softmax(unittest.TestCase):
    def emit(self, path, names):
        p = compile_fixture(path)
        self.assertEqual(p.returncode, 0, p.stderr)
        validate_ops(p.stdout, ['pto.' + op for op in names])
        lines = [line.strip() for line in p.stdout.splitlines()
                 if line.strip().startswith('pto.t')]
        self.assertEqual([line.split()[0][4:] for line in lines], names)
        return p.stdout, [re.findall(SSA, line) for line in lines]

    def test_softmax(self):
        ir, ops = self.emit(ROOT/'e2e/softmax/softmax.cpp', [
            'tload', 'trowmax', 'trowexpand', 'tsub', 'texp', 'trowsum',
            'trowexpand', 'tdiv', 'tstore'])
        (_, x), maximum, peak, shift, exp, total, sums, div, store = ops
        self.assertEqual((len(maximum), len(total)), (3, 3))
        self.assertEqual(len({x, maximum[1], maximum[2], shift[-1], exp[-1],
                              total[1], total[2], div[-1], peak[-1], sums[-1]}), 10)
        self.assertEqual(maximum[0], x)
        self.assertEqual(peak[0], maximum[-1])
        self.assertEqual(shift[:2], [x, peak[-1]])
        self.assertEqual(exp[0], shift[-1])
        self.assertEqual(total[0], exp[-1])
        self.assertEqual(sums[0], total[-1])
        self.assertEqual(div[:2], [exp[-1], sums[-1]])
        self.assertEqual(store[0], div[-1])
        self.assertIn('16x8xf32, valid=16x1', ir)
        Path('softmax.pto').write_text(ir)

    def test_mul_div(self):
        ir, ops = self.emit(TESTS/'positive/mul_div.cpp',
                            ['tload', 'tload', 'tmul', 'tdiv', 'tstore'])
        (_, x), (_, y), mul, div, store = ops
        self.assertEqual(mul[:2], [x,y])
        self.assertEqual(div[:2], [mul[-1],y])
        self.assertEqual(store[0], div[-1])
        Path('mul_div.pto').write_text(ir)

    def test_reject(self):
        for name, reason in [('row_mismatch', 'row count'), ('row_uninit', 'uninitialized')]:
            with self.subTest(name=name):
                p = compile_fixture(TESTS/'negative'/f'{name}.cpp')
                self.assertEqual(p.returncode, 1)
                self.assertIn('error: PTO:', p.stderr)
                self.assertIn(reason, p.stderr)
                self.assertFalse(p.stdout)
