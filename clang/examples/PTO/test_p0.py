# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""P0 contract: check structure by following SSA bindings, not fixed names."""
from pathlib import Path
import os
import re
import subprocess
import unittest

TEMPLATE = Path('vector.cpp').read_text()
DIRECT = TEMPLATE.replace('combine(out, x, y);', 'add_into(out, x, y);')
GUARD = DIRECT.replace('long blocks)', 'long blocks, bool write)').replace(
    'store(c, out, i);', 'if (write) { store(c, out, i); }')


def static(rows, cols):
    return DIRECT.replace(
        'using V = VecTile<float, 1, 256>;',
        f'constexpr int W = {cols // 2} * 2; using V = VecTile<float, {rows}, W>;').replace(
            'V x, y, out;', 'V out; V y, x;').replace(
                'load(x, a, i);\n    load(y, b, i);', 'load(y, b, i);\n    load(x, a, i);')


class P0(unittest.TestCase):
    def translate(self, src, error=None, at=None):
        r = subprocess.run([os.getenv('CLANG', 'clang++'), '-std=c++20', '-x', 'c++',
                            '-fsyntax-only', '-Xclang', '-load', '-Xclang', './PTO.so',
                            '-Xclang', '-plugin', '-Xclang', 'emit-pto', '-'],
                           input=src, capture_output=True, text=True, timeout=15)
        if error:
            self.assertEqual(r.returncode, 1, r.stderr)
            self.assertEqual(r.stdout, '')
            line = next(i for i, l in enumerate(src.splitlines(), 1) if at in l)
            self.assertRegex(r.stderr, rf'<stdin>:{line}:\d+: error: .*{error}')
            return r.stderr
        self.assertEqual(r.returncode, 0, r.stderr)
        return r.stdout

    def check(self, src, rows, cols, name, guarded=False):
        ir = self.translate(src)
        self.assertIn('pto.target_arch = "a5"', ir)
        self.assertIn('pto.entry', ir)
        self.assertIn('kernel_kind<vector>', ir)
        self.assertIn(f'!pto.tile_buf<vec, {rows}x{cols}xf32>', ir)
        self.assertIn(f'!pto.partition_tensor_view<{rows}x{cols}xf32>', ir)
        self.assertNotIn('func.call', ir)
        for op, count in [('make_tensor_view', 3), ('partition_view', 3),
                          ('alloc_tile', 3), ('tload', 2), ('tadd', 1), ('tstore', 1)]:
            self.assertEqual(ir.count('pto.' + op + ' '), count)
        args = re.findall(r'%\w+', next(l for l in ir.splitlines() if 'func.func' in l))
        a, b, c, n = args[:4]
        constants = dict(re.findall(r'(%\w+) = arith.constant (\d+) : index', ir))
        iv, zero, end, step = re.search(r'scf.for (%\w+) = (%\w+) to (%\w+) step (%\w+)', ir).groups()
        self.assertEqual((constants[zero], end, constants[step]), ('0', n, '1'))
        mul = {v: (x, int(constants[y])) for v,x,y in re.findall(
            r'(%\w+) = arith.muli (%\w+), (%\w+)', ir)}
        views, parts, loaded = {}, {}, {}
        tiles = set(re.findall(r'(%\w+) = pto.alloc_tile', ir))
        self.assertEqual(len(tiles), 3)
        for line in ir.splitlines():
            names = re.findall(r'%\w+', line)
            if 'pto.make_tensor_view' in line:
                v, base, h, w, stride, unit = names
                self.assertEqual(mul[h], (n, rows))
                self.assertEqual([int(constants[x]) for x in (w,stride,unit)], [cols,cols,1])
                views[v] = base
            elif 'pto.partition_view' in line:
                p, v, off, z, r, w = names
                self.assertEqual(mul[off], (iv, rows))
                self.assertEqual([int(constants[x]) for x in (z,r,w)], [0,rows,cols])
                parts[p] = views[v]
            elif 'pto.tload ' in line:
                p, tile = names
                loaded[tile] = parts[p]
            elif 'pto.tadd ' in line:
                x, y, dst = names
                self.assertEqual({x, y, dst}, tiles)
                self.assertEqual((loaded[x], loaded[y]), (a, b))
            elif 'pto.tstore ' in line:
                result, part = names
                self.assertEqual((result, parts[part]), (dst, c))
        if guarded:
            self.assertRegex(ir, rf'scf.if {args[4]} \{{\s*pto.tstore [^\n]+\s*\}}')
        else:
            self.assertNotIn('scf.if', ir)
        Path(name+'.pto').write_text(ir)

    def test_V01(self):
        self.check(static(16,64), 16,64,'v01')

    def test_V02(self):
        self.check(static(32,32), 32,32,'v02')

    def test_V03(self):
        self.check(DIRECT,1,256,'v03')

    def test_V04(self):
        self.check(GUARD,1,256,'v04',True)

    def test_V05(self):
        self.check(TEMPLATE,1,256,'v05')
        self.check(TEMPLATE.replace('add_into(dst, a, b);',
            'if constexpr (sizeof(V) > 0) { add_into(dst, a, b); }'),1,256,'v05_const')

    def test_V06(self):
        s = DIRECT.replace('1, 256','16, 64').replace('V x, y, out;',
            'V x, y; VecTile<float, 32, 32> out;')
        diag = self.translate(s,'no matching function','add_into(out')
        for shape in ['16, 64', '32, 32']:
            self.assertIn(shape, diag)

    def test_V07(self):
        self.translate(DIRECT.replace('1, 256','1, blocks'), 'constant expression','using V')

    def test_V08(self):
        s = DIRECT.replace('using namespace pto;', '''using namespace pto;
namespace other { template<class V> void add_into(V&, V&, V&); }''')
        self.translate(s.replace('add_into(out','other::add_into(out'), 'unsupported call','other::add_into')

    def test_reject_implicit_cast_and_side_effects(self):
        self.translate(DIRECT.replace('i < blocks','i < (short)blocks'), 'unsupported','vector_add(')
        self.translate(DIRECT.replace('load(x, a, i);','load(x, a, i++);'), 'unsupported','load(x')
        self.translate(DIRECT.replace('V x, y, out;', 'V x, y, out; int z = 2;'), 'unsupported','V x, y')


if __name__ == '__main__':
    unittest.main()
