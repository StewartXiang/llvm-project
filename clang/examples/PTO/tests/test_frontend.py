# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Check P0 by following the emitted SSA edges, independent of SSA names."""

import os
from pathlib import Path
import re
import subprocess
import unittest

TESTS = Path(__file__).resolve().parent
ROOT = TESTS.parent
SSA = r"%[\w.$-]+"
VEC = (1, 256)


def validate_ops(ir, extra=()):
    allowed = {'pto.alloc_tile', 'pto.make_tensor_view', 'pto.partition_view',
               'pto.tload', 'pto.tstore', 'pto.tadd', 'scf.for', 'scf.if',
               'arith.constant', 'arith.muli', *extra}
    for line in ir.splitlines():
        text = line.strip()
        if not text or text.startswith(('!', 'module ', 'func.func ', '}')) or text == 'return':
            continue
        op = re.sub(r'^%[\w.$-]+\s*=\s*', '', text).split()[0]
        if op not in allowed:
            raise AssertionError(f'unexpected operation: {op}')


def compile_fixture(source):
    plugin = os.environ.get("PTO_PLUGIN", str(ROOT / "PTO.so"))
    cmd = [os.environ.get("CLANG", "clang++"), "-std=c++20", "-fsyntax-only",
           "-Xclang", "-load", "-Xclang", plugin, "-Xclang", "-plugin",
           "-Xclang", "emit-pto", f"-I{ROOT / 'include'}", str(source)]
    return subprocess.run(cmd, capture_output=True, text=True, timeout=30)


class Positive(unittest.TestCase):
    def check(self, name, signature, shapes, trace):
        """p = GM pointer, n = block count, b = bool. Trace uses argument
        positions for GM/conditions and tile IDs in order of first use.
        """
        result = compile_fixture(TESTS / 'positive' / (name + '.cpp'))
        self.assertEqual(result.returncode, 0, result.stderr)
        ir = result.stdout
        validate_ops(ir)
        self.assertIn('pto.target_arch = "a5"', ir)
        self.assertIn('pto.entry', ir)
        self.assertIn('kernel_kind<vector>', ir)
        self.assertNotIn('func.call', ir)
        functions = re.findall(r'func.func\s+@(\w+)\s*\(([^)]*)\)', ir)
        self.assertEqual(len(functions), 1, ir)
        fn, params = functions[0]
        self.assertEqual(fn, 'vector_add' if name.startswith('v0') else name)
        args = re.findall(SSA, params)
        types = {'p': '!pto.ptr<f32>', 'n': 'index', 'b': 'i1'}
        self.assertEqual([t.strip() for t in re.findall(r':\s*([^,]+)', params)],
                         [types[s] for s in signature])
        count = args[signature.index('n')]
        aliases = {a: (int(r), int(c)) for a, r, c in re.findall(
            r'(!\w+)\s*=\s*!pto\.(?:tile_buf<vec,\s*|partition_tensor_view<)(\d+)x(\d+)xf32>', ir)}
        constants, products, views, parts, tiles = {}, {}, {}, {}, {}
        used, events, scopes = [], [], []

        def tile(value):
            self.assertIn(value, tiles)
            if value not in used:
                used.append(value)
            return used.index(value)

        for line in map(str.strip, ir.splitlines()):
            ids = re.findall(SSA, line)
            if 'arith.constant' in line:
                constants[ids[0]] = int(line.split('arith.constant')[1].split()[0])
            elif 'arith.muli' in line:
                dst, x, y = ids
                products[dst] = (x, constants[y])
            elif 'pto.make_tensor_view' in line:
                view, base, height, width, stride, unit = ids
                n, rows = products[height]
                cols = constants[width]
                self.assertEqual((n, constants[stride], constants[unit]), (count, cols, 1))
                views[view] = (args.index(base), (rows, cols))
            elif 'pto.alloc_tile' in line:
                tiles[ids[0]] = aliases[line.split(':')[-1].strip()]
            elif line.startswith('scf.for'):
                iv, lo, hi, step = ids
                self.assertEqual((constants[lo], hi, constants[step]), (0, count, 1))
                events.append('for')
                scopes.append(iv)
            elif line.startswith('scf.if'):
                events.append(('if', args.index(ids[0])))
                scopes.append(None)
            elif re.match(r'}\s*else\s*{', line):
                self.assertIsNone(scopes[-1])
                events.append('else')
            elif line == '}' and scopes:
                scopes.pop()
                events.append('end')
            elif 'pto.partition_view' in line:
                part, view, off, zero, r, c = ids
                shape = (constants[r], constants[c])
                self.assertEqual(constants[zero], 0)
                self.assertEqual(views[view][1], shape)
                self.assertEqual(aliases[line.split('->')[-1].strip()], shape)
                active_iv = next(x for x in reversed(scopes) if x)
                self.assertEqual(products[off], (active_iv, shape[0]))
                parts[part] = views[view]
            elif line.startswith(('pto.tload ', 'pto.tstore ')):
                load = line.startswith('pto.tload ')
                part, buf = ids if load else reversed(ids)
                arg, shape = parts.pop(part)
                self.assertEqual(tiles[buf], shape)
                events.append(('load' if load else 'store', arg, tile(buf)))
            elif line.startswith('pto.tadd '):
                self.assertEqual(len(ids), 3)
                self.assertEqual(len({tiles[x] for x in ids}), 1)
                events.append(('add', *map(tile, ids)))

        self.assertEqual(events, trace)
        self.assertFalse(parts)
        self.assertFalse(scopes)
        self.assertEqual([tiles[x] for x in used], shapes)
        self.assertEqual(ir.count('pto.alloc_tile'), len(shapes))
        self.assertEqual(len(tiles), len(shapes))
        self.assertEqual(ir.count('pto.make_tensor_view'), signature.count('p'))
        self.assertEqual(ir.count('pto.partition_view'), sum(
            e[0] in ('load', 'store') for e in trace))
        Path(name + '.pto').write_text(ir)

    def vector(self, name, shape=VEC, reverse=False, swap=False):
        loads = [('load', 0, 0), ('load', 1, 1)]
        if reverse:
            loads = [('load', 1, 0), ('load', 0, 1)]
        order = (1, 0) if reverse != swap else (0, 1)
        self.check(name, 'pppn', [shape] * 3,
                   ['for', *loads, ('add', *order, 2), ('store', 2, 2), 'end'])

    def test_v01(self):
        self.vector('v01', (16, 64), reverse=True)

    def test_v02(self):
        self.vector('v02', (32, 32), reverse=True)

    def test_v03(self):
        self.vector('v03')

    def test_v04(self):
        self.check('v04', 'pppnb', [VEC] * 3, [
            'for', ('load', 0, 0), ('load', 1, 1), ('add', 0, 1, 2),
            ('if', 4), ('store', 2, 2), 'end', 'end'])

    def test_v05(self):
        self.vector('v05')

    def test_v05_const(self):
        self.vector('v05_const')

    def test_nested(self):
        self.vector('nested')

    def test_swapped(self):
        self.vector('swapped', swap=True)

    def test_copy(self):
        self.check('copy', 'pnp', [VEC], ['for', ('load', 2, 0), ('store', 0, 0), 'end'])

    def test_chain(self):
        self.check('chain', 'pppn', [VEC] * 4, [
            'for', ('load', 0, 0), ('load', 1, 1), ('add', 0, 1, 2),
            ('add', 2, 0, 3), ('store', 2, 3), 'end'])

    def test_multi(self):
        self.check('multi', 'pppnpp', [VEC] * 5, [
            'for', ('load', 0, 0), ('load', 2, 1), ('load', 5, 2),
            ('add', 0, 1, 3), ('store', 1, 3), ('add', 1, 2, 4),
            ('store', 4, 4), 'end'])

    def test_branches(self):
        self.check('branches', 'bpnpbpp', [VEC] * 3, [
            'for', ('load', 1, 0), ('load', 3, 1), ('if', 0),
            ('add', 0, 1, 2), ('store', 5, 2), 'else', ('store', 5, 0),
            'end', ('if', 4), ('store', 6, 1), 'end', 'end'])

    def test_two_loops(self):
        self.check('two_loops', 'pppn', [VEC], [
            'for', ('load', 0, 0), ('store', 2, 0), 'end',
            'for', ('load', 1, 0), ('store', 2, 0), 'end'])

    def test_mixed_shapes(self):
        self.check('mixed_shapes', 'pppnp', [(16, 64), (32, 32)], [
            'for', ('load', 0, 0), ('store', 2, 0),
            ('load', 1, 1), ('store', 4, 1), 'end'])

    def test_reuse(self):
        self.check('reuse', 'ppn', [VEC] * 2, [
            'for', ('load', 0, 0), ('load', 0, 1),
            ('add', 0, 1, 0), ('store', 1, 0), 'end'])


class Negative(unittest.TestCase):
    def reject(self, name, reason, anchor=None):
        source = TESTS / 'negative' / (name + '.cpp')
        result = compile_fixture(source)
        self.assertEqual(result.returncode, 1, result.stderr)
        self.assertEqual(result.stdout, '')
        line = r'\d+'
        if anchor:
            line = str(next(i for i, text in enumerate(source.read_text().splitlines(), 1)
                            if anchor in text))
        self.assertRegex(result.stderr, rf'{name}\.cpp:{line}:\d+: error: .*{reason}')
        return result.stderr

    def test_v06(self):
        diag = self.reject('v06', 'no matching function', 'add_into(out')
        for shape in ['16, 64', '32, 32']:
            self.assertIn(shape, diag)

    def test_v07(self):
        self.reject('v07', 'constant expression', 'using V')

    def test_v08(self):
        self.reject('v08', 'unsupported call', 'other::add_into')

    def test_recursive(self):
        self.reject('recursive', 'recursive helper')

    def test_uninitialized(self):
        self.reject('uninitialized', 'uninitialized tile', 'add_into(')

    def test_conditional_init(self):
        self.reject('conditional_init', 'uninitialized tile', 'store(')

    def test_bad_step(self):
        self.reject('bad_step', 'unsupported loop')

    def test_inclusive(self):
        self.reject('inclusive', 'unsupported loop')

    def test_cast_bound(self):
        self.reject('cast_bound', 'unsupported loop')

    def test_shift(self):
        self.reject('shift', 'unsupported block index', 'load(x')

    def test_side_effect(self):
        self.reject('side_effect', 'unsupported block index', 'load(x')

    def test_mutable_local(self):
        self.reject('mutable_local', 'unsupported', 'int z')
