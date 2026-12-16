# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
import re
import unittest
from pathlib import Path
from test_frontend import TESTS, compile_fixture, validate_ops, SSA


class Extensions(unittest.TestCase):
    def emit(self, name, *extra):
        p = compile_fixture(TESTS/'positive'/f'{name}.cpp')
        self.assertEqual(p.returncode, 0, p.stderr)
        validate_ops(p.stdout, extra)
        Path(name+'.pto').write_text(p.stdout)
        return p.stdout

    def test_precision(self):
        ir = self.emit('precision')
        for ty in ('f16', 'f32'):
            self.assertEqual(ir.count(f'!pto.ptr<{ty}>'), 2)
            self.assertIn(f'!pto.tile_buf<vec, 16x64x{ty}>', ir)
            self.assertIn(f'!pto.partition_tensor_view<16x64x{ty}>', ir)
            self.assertIn(f'!pto.tensor_view<?x?x{ty}>', ir)

    def test_arithmetic(self):
        ir = self.emit('arithmetic', 'pto.tneg', 'pto.tsub')
        ops = [re.findall(SSA, line) for line in ir.splitlines()
               if line.strip().startswith(('pto.tload ', 'pto.tneg ', 'pto.tsub ', 'pto.tstore '))]
        (_, x), (_, y), (a, tmp), (b, c, out), (d, _) = ops
        self.assertEqual((a,b,c,d), (x,tmp,y,out))

    def test_tail(self):
        ir = self.emit('tail', 'arith.subi', 'arith.minui')
        self.assertIn('16x64xf32, valid=?x?', ir)
        self.assertIn('!pto.partition_tensor_view<?x64xf32>', ir)
        loop = ir.split('scf.for ')[1]
        iv, _, height, step = re.findall(SSA, loop.splitlines()[0])
        self.assertIn(f'{step} = arith.constant 16 : index', ir)
        tail = re.search(r'(%\w+) = arith.subi '+height+', '+iv, loop)[1]
        valid = re.search(r'(%\w+) = arith.minui '+tail+', '+step, loop)[1]
        self.assertEqual(ir.count(f'shape = [{height},'), 3)
        self.assertEqual(loop.count(f'offsets = [{iv},'), 3)
        self.assertEqual(loop.count(f'sizes = [{valid},'), 3)
        self.assertEqual(loop.count(f'pto.alloc_tile valid_row = {valid} valid_col ='), 3)

    def test_rejections(self):
        for name, msg in [('wrong_precision','dtype'),('wrong_step','step'),
                          ('layout','row-major')]:
            with self.subTest(name=name):
                p = compile_fixture(TESTS/'negative'/f'{name}.cpp')
                self.assertEqual(p.returncode, 1)
                self.assertEqual(p.stdout, '')
                self.assertIn(msg, p.stderr)

    def test_unknown_ir_is_not_ignored(self):
        with self.assertRaisesRegex(AssertionError, 'unexpected operation'):
            validate_ops('%tmp = pto.unexpected %a')
