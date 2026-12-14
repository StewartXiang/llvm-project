# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Run from this directory after building PTO.so. Keep IR for PTOAS checks."""
import os
from pathlib import Path
import subprocess
import unittest

SOURCE = Path('vector.cpp').read_text()
DIRECT = SOURCE.replace('combine(out, x, y);', 'add_into(out, x, y);')


class Frontend(unittest.TestCase):
    def compile(self, source, error=None):
        p = subprocess.run([os.getenv('CLANG', 'clang++'), '-std=c++20', '-x', 'c++',
                            '-fsyntax-only', '-Xclang', '-load', '-Xclang', './PTO.so',
                            '-Xclang', '-plugin', '-Xclang', 'emit-pto', '-'],
                           input=source, text=True, capture_output=True)
        if error:
            self.assertNotEqual(p.returncode, 0)
            self.assertEqual(p.stdout, '')
            self.assertIn(error, p.stderr)
            return
        self.assertEqual(p.returncode, 0, p.stderr)
        self.assertIn('pto.entry', p.stdout)
        return p.stdout

    def test_direct_and_template(self):
        ir = self.compile(SOURCE)
        self.assertEqual(ir, self.compile(DIRECT))
        self.assertIn('!pto.tile_buf<vec, 1x256xf32>', ir)
        self.assertEqual(ir.count('pto.alloc_tile'), 3)
        self.assertEqual(ir.count('pto.partition_view'), 3)
        self.assertEqual(ir.count('pto.tload '), 2)
        self.assertEqual(ir.count('pto.tadd '), 1)
        self.assertNotIn('func.call', ir)
        self.assertRegex(ir, r'(?s)scf.for %i = %z to %n step %one \{.*?'
                         r'pto.tadd ins\(%x, %y .*?outs\(%out .*?pto.tstore ins\(%out ')
        Path('loop.pto').write_text(ir)

    def test_shapes(self):
        for rows, cols in [(16, 64), (32, 32)]:
            ir = self.compile(DIRECT.replace('1, 256', f'{rows}, {cols}'))
            self.assertIn(f'{rows}x{cols}xf32', ir)
            self.assertIn('arith.muli %i, %rows', ir)
            Path(f'add_{rows}x{cols}.pto').write_text(ir)

    def test_condition(self):
        src = SOURCE.replace('long blocks)', 'long blocks, bool write)').replace(
            'store(c, out, i);', 'if (write) store(c, out, i);')
        ir = self.compile(src)
        self.assertRegex(ir, r'scf.if %write \{\s*pto.tstore')
        Path('guard.pto').write_text(ir)

    def test_local_names(self):
        self.assertEqual(self.compile(SOURCE), self.compile(SOURCE.replace('out', 'rows')))

    def test_operands(self):
        ir = self.compile(SOURCE.replace('dst, a, b);', 'dst, b, a);'))
        self.assertIn('pto.tadd ins(%y, %x ', ir)

    def test_shape_mismatch(self):
        self.compile(DIRECT.replace('V x, y, out;', 'V x, y; VecTile<float, 2, 128> out;'),
                     'no matching function')

    def test_dynamic_capacity(self):
        self.compile(SOURCE.replace('1, 256', '1, blocks'), 'constant expression')

    def test_unknown_callee(self):
        src = DIRECT.replace('using namespace pto;', '''using namespace pto;
namespace other { template<class V> void add_into(V&, V&, V&); }''')
        self.compile(src.replace('add_into(out', 'other::add_into(out'), 'unsupported call')

    def test_no_silent_miscompile(self):
        for old, new in [('++i', 'i += 2'), ('i < blocks', 'i <= blocks'),
                         ('a, i);', 'a, i + 1);'), ('load(y, b', 'load(y, a'),
                         ('store(c, out', 'store(c, x'), ('combine(out', 'combine(x')]:
            with self.subTest(new=new):
                self.compile(SOURCE.replace(old, new), 'unsupported')


if __name__ == '__main__':
    unittest.main()
