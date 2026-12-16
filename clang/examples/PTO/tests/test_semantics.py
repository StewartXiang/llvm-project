# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Multi-semantic coverage for C++ constructs recognized by the plugin."""
import re
import unittest
from test_frontend import TESTS, compile_fixture, validate_ops, SSA

SEM = TESTS / "semantics"


def _defs(ir):
    out = {}
    for line in ir.splitlines():
        m = re.match(r"\s*(%[\w.$-]+) = (.*)$", line)
        if m:
            out[m.group(1)] = m.group(2).strip()
    return out


def _expr(ssa, defs):
    if not ssa.startswith("%") or ssa not in defs:
        return ssa
    rhs = defs[ssa]
    m = re.match(r"arith\.constant (true|false|-?\d+)", rhs)
    if m:
        return m.group(1)
    m = re.match(r"arith\.cmpi (\w+), (%[\w.$-]+), (%[\w.$-]+)", rhs)
    if m:
        op, a, b = m.groups()
        return f"cmpi({op},{_expr(a, defs)},{_expr(b, defs)})"
    m = re.match(r"arith\.(\w+) (%[\w.$-]+), (%[\w.$-]+)", rhs)
    if m:
        op, a, b = m.groups()
        return f"{op}({_expr(a, defs)},{_expr(b, defs)})"
    m = re.match(r"arith\.select (%[\w.$-]+), (%[\w.$-]+), (%[\w.$-]+)", rhs)
    if m:
        c, a, b = m.groups()
        return f"select({_expr(c, defs)},{_expr(a, defs)},{_expr(b, defs)})"
    return rhs.split(" :")[0]


def _regions(ir):
    """Return (text, stack) for each non-region statement.
    stack holds ('if', cond) and ('for', iv) entries.
    """
    stack, rows = [], []
    for line in ir.splitlines():
        s = line.strip()
        if s.startswith("scf.if "):
            stack.append(("if", s.split()[1]))
            continue
        if s.startswith("scf.for "):
            stack.append(("for", s.split()[1]))
            continue
        if s == "} else {":
            if stack and stack[-1][0] == "if":
                stack[-1] = ("if-else", stack[-1][1])
            continue
        if s == "}":
            if stack:
                stack.pop()
            continue
        rows.append((s, list(stack)))
    return rows


class Semantics(unittest.TestCase):
    def emit(self, name, *extra):
        p = compile_fixture(SEM / "positive" / (name + ".cpp"))
        self.assertEqual(p.returncode, 0, p.stderr)
        validate_ops(p.stdout, extra)
        return p.stdout

    def reject(self, name, message, anchor=None):
        source = SEM / "negative" / (name + ".cpp")
        p = compile_fixture(source)
        self.assertEqual(p.returncode, 1, p.stderr)
        self.assertEqual(p.stdout, "")
        self.assertIn(message, p.stderr)
        if anchor is not None:
            line = next(i for i, text in
                        enumerate(source.read_text().splitlines(), 1)
                        if anchor in text)
            self.assertIn(f"{name}.cpp:{line}:", p.stderr)

    def test_alias(self):
        ir = self.emit("alias")
        self.assertIn("!pto.tile_buf<vec, 16x64xf32>", ir)
        self.assertEqual(ir.count("pto.alloc_tile"), 1)
        self.assertEqual(ir.count("pto.tload"), 1)
        self.assertEqual(ir.count("pto.tstore"), 1)

    def test_constexpr_static(self):
        ir = self.emit("constexpr_static")
        self.assertIn("!pto.tile_buf<vec, 16x64xf32>", ir)
        self.assertNotIn("func.call", ir)

    def test_if_constexpr_keep(self):
        ir = self.emit("if_constexpr_keep")
        self.assertEqual(ir.count("pto.alloc_tile"), 2)
        self.assertIn("pto.tadd", ir)
        self.assertIn("pto.tstore", ir)
        self.assertNotIn("func.call", ir)

    def test_conditions(self):
        ir = self.emit("conditions", "arith.cmpi", "arith.andi",
                       "arith.ori", "arith.xori")
        for op in ("arith.cmpi sgt", "arith.cmpi slt", "arith.cmpi eq",
                   "arith.andi", "arith.ori", "arith.xori"):
            self.assertIn(op, ir)
        defs = _defs(ir)
        rows = _regions(ir)
        m = re.search(r"scf\.for (%[\w.$-]+) = ", ir)
        loop_iv = m.group(1)
        conds = {}
        for text, stack in rows:
            ifs = [c for k, c in stack if k in ("if", "if-else")]
            if text.startswith("pto.tadd "):
                conds[text] = tuple(_expr(c, defs) for c in ifs)
            if text.startswith("pto.tstore "):
                conds[text] = tuple(_expr(c, defs) for c in ifs)
        normalized = list(conds.values())
        self.assertIn(("andi(cmpi(sgt,%arg3,1),%arg4)",), normalized)
        self.assertIn(("xori(%arg4,true)",), normalized)
        self.assertIn((f"cmpi(slt,{loop_iv},%arg3)",), normalized)
        self.assertIn(("ori(cmpi(eq,%arg3,1),%arg4)",), normalized)

    def test_entry_guard(self):
        ir = self.emit("entry_guard", "arith.cmpi", "arith.xori")
        defs = _defs(ir)
        ifs = [_expr(c, defs) for c in
               re.findall(r"scf\.if (%[\w.$-]+) \{", ir)]
        self.assertEqual(ifs, ["xori(cmpi(eq,%arg2,0),true)",
                               "xori(xori(%arg3,true),true)"])
        for text, stack in _regions(ir):
            if any(text.startswith(p) for p in ("pto.alloc_tile",
                                                 "pto.tload", "pto.tstore")):
                self.assertEqual(sum(k == "if" for k, _ in stack), 2, text)
        self.assertRegex(ir, r"scf\.for %\w+ = %\w+ to %arg2 step")

    def test_helper_args(self):
        ir = self.emit("helper_args")
        self.assertEqual(ir.count("pto.alloc_tile"), 3)
        self.assertEqual(ir.count("pto.tload"), 2)
        self.assertEqual(ir.count("pto.tadd"), 1)
        self.assertEqual(ir.count("pto.tstore"), 1)
        self.assertNotIn("func.call", ir)
        # Resolve the SSA dataflow: x<-a, y<-b, out=x+y, store(out)->c.
        bases = {}
        for m in re.finditer(
                r"(%[\w.$-]+) = pto\.make_tensor_view (%arg\d),", ir):
            bases[m.group(1)] = m.group(2)
        parts = {}
        for m in re.finditer(
                r"(%[\w.$-]+) = pto\.partition_view (%[\w.$-]+),", ir):
            parts[m.group(1)] = bases[m.group(2)]
        loads = re.findall(
            r"pto\.tload ins\((%[\w.$-]+) : !P\d\) outs\((%[\w.$-]+) : !V\d\)", ir)
        self.assertEqual(dict((t, parts[p]) for p, t in loads),
                         {"%t0": "%arg0", "%t1": "%arg1"})
        m = re.search(r"pto\.tadd ins\((%[\w.$-]+), (%[\w.$-]+) : !V\d, !V\d\) outs\((%[\w.$-]+)", ir)
        self.assertEqual(m.groups(), ("%t0", "%t1", "%t2"))
        m = re.search(r"pto\.tstore ins\((%[\w.$-]+) : !V\d\) outs\((%[\w.$-]+) : !P\d\)", ir)
        self.assertEqual((m.group(1), parts[m.group(2)]), ("%t2", "%arg2"))

    def test_auto_ref(self):
        ir = self.emit("auto_ref")
        self.assertEqual(ir.count("pto.alloc_tile"), 1)
        self.assertEqual(ir.count("pto.tload"), 1)
        self.assertEqual(ir.count("pto.tstore"), 1)
        self.assertRegex(ir, r"pto\.tload ins\(%[\w.$-]+ : !P0\) outs\(%t0 : !V0\)")
        self.assertRegex(ir, r"pto\.tstore ins\(%t0 : !V0\)")

    def test_scalar_alias(self):
        ir = self.emit("scalar_alias")
        self.assertRegex(ir, r"scf\.for %\w+ = %\w+ to %arg2 step")
        self.assertRegex(ir, r"scf\.if %arg3 \{")

    def test_scalar_expr(self):
        ir = self.emit("scalar_expr", "arith.subi", "arith.cmpi",
                       "arith.andi")
        self.assertRegex(ir, r"arith\.subi %arg2, %\w+ : index")
        self.assertRegex(ir, r"arith\.cmpi sgt, %arg2, %\w+ : index")
        self.assertRegex(ir, r"arith\.cmpi slt, %\w+, %\w+ : index")
        self.assertIn("arith.andi", ir)

    def test_else_init(self):
        ir = self.emit("else_init")
        self.assertEqual(ir.count("pto.tload"), 2)
        self.assertEqual(ir.count("pto.tstore"), 1)
        self.assertIn("} else {", ir)

    def test_range_loop(self):
        ir = self.emit("range_loop")
        self.assertRegex(ir, r"func\.func @range_loop\([^)]*%arg3: index, %arg4: index\)")
        self.assertRegex(ir, r"scf\.for %\w+ = %arg3 to %arg4 step %\w+ \{")
        self.assertIn("pto.tload", ir)
        self.assertIn("pto.tstore", ir)

    def test_derived_bound(self):
        ir = self.emit("derived_bound", "arith.subi")
        self.assertRegex(ir, r"(%\w+) = arith\.subi %arg2, %\w+ : index")
        self.assertRegex(ir, r"scf\.for %\w+ = %\w+ to %\w+ step %\w+ \{")

    def test_pointer_offset(self):
        ir = self.emit("pointer_offset", "pto.addptr")
        self.assertEqual(ir.count("pto.addptr"), 2)
        self.assertEqual(ir.count("arith.constant 1024 : index"), 1)
        self.assertRegex(
            ir, r"%\w+ = pto\.addptr %arg\d, %\w+ : !pto\.ptr<f32>, index -> !pto\.ptr<f32>")
        self.assertEqual(ir.count("pto.make_tensor_view"), 2)

    def test_unsigned_cmp(self):
        ir = self.emit("unsigned_cmp", "pto.addptr", "arith.cmpi")
        self.assertIn("arith.constant 4294967295 : index", ir)
        self.assertIn("arith.constant 2147483648 : index", ir)
        self.assertRegex(ir, r"arith\.cmpi ugt, %\w+, %\w+ : index")
        self.assertIn("pto.addptr", ir)

    def test_helper_const_narrow(self):
        ir = self.emit("helper_const_narrow")
        bases = dict(re.findall(
            r"(%[\w.$-]+) = pto\.make_tensor_view (%arg\d),", ir))
        m = re.search(
            r"pto\.tload ins\((%[\w.$-]+) : !P\d\) outs\((%[\w.$-]+) : !V\d\)", ir)
        p, tile = m.groups()
        side = re.search(
            r"(%[\w.$-]+) = pto\.partition_view (%[\w.$-]+),", ir)
        self.assertEqual(bases[side.group(2)], "%arg1")
        self.assertEqual(tile, "%t0")

    def test_helper_scalar_expr(self):
        ir = self.emit("helper_scalar_expr", "arith.subi", "arith.cmpi")
        self.assertIn("arith.subi %arg2,", ir)
        self.assertRegex(ir, r"arith\.cmpi sgt, %\w+, %\w+ : index")
        self.assertEqual(ir.count("pto.tload"), 1)
        self.assertEqual(ir.count("pto.tadd"), 1)
        self.assertEqual(ir.count("pto.tstore"), 1)
        self.assertNotIn("func.call", ir)

    def test_ternary(self):
        ir = self.emit("ternary", "arith.select", "arith.cmpi")
        self.assertEqual(ir.count("arith.select"), 2)
        self.assertRegex(ir, r"arith\.select %\w+, %\w+, %\w+ : index")
        self.assertRegex(ir, r"arith\.select %\w+, %\w+, %\w+ : i1")

    def test_bool_compare(self):
        ir = self.emit("bool_compare", "arith.cmpi", "arith.xori")
        self.assertEqual(ir.count("scf.if"), 2)
        self.assertIn("arith.xori", ir)
        self.assertIn("arith.cmpi sgt", ir)

    def test_helper_two_shapes(self):
        ir = self.emit("helper_two_shapes")
        self.assertIn("!pto.tile_buf<vec, 16x64xf32>", ir)
        self.assertIn("!pto.tile_buf<vec, 32x32xf32>", ir)
        self.assertEqual(ir.count("pto.alloc_tile"), 2)
        self.assertEqual(ir.count("pto.tload"), 2)
        self.assertEqual(ir.count("pto.tstore"), 2)
        self.assertNotIn("func.call", ir)

    def test_namespace_alias(self):
        ir = self.emit("namespace_alias")
        self.assertIn("pto.tload", ir)
        self.assertIn("pto.tstore", ir)

    def test_block_shadow(self):
        ir = self.emit("block_shadow")
        self.assertIn("!pto.tile_buf<vec, 16x64xf32>", ir)
        self.assertIn("!pto.tile_buf<vec, 8x64xf32>", ir)
        self.assertEqual(ir.count("pto.alloc_tile"), 2)
        self.assertEqual(ir.count("pto.tload"), 2)
        self.assertEqual(ir.count("pto.tstore"), 2)

    def test_constexpr_local(self):
        ir = self.emit("constexpr_local")
        self.assertIn("!pto.tile_buf<vec, 16x64xf32>", ir)
        self.assertEqual(ir.count("pto.tadd"), 1)
        self.assertEqual(ir.count("pto.tstore"), 1)

    def test_helper_pointer_offset(self):
        ir = self.emit("helper_pointer_offset", "pto.addptr")
        self.assertEqual(ir.count("pto.addptr"), 1)
        self.assertRegex(
            ir, r"pto\.make_tensor_view %v\d+, shape = \[%v\d+, %v\d+\]")
        self.assertEqual(ir.count("pto.tload"), 1)
        self.assertEqual(ir.count("pto.tstore"), 1)

    def test_const_divisor(self):
        ir = self.emit("const_divisor", "arith.divsi")
        self.assertRegex(ir, r"arith\.divsi %arg2, %\w+ : index")
        self.assertRegex(ir, r"scf\.for %\w+ = %\w+ to %\w+ step")

    def test_guard_braced(self):
        ir = self.emit("guard_braced", "arith.cmpi", "arith.xori")
        self.assertEqual(ir.count("scf.if"), 1)
        self.assertIn("pto.tload", ir)
        self.assertIn("pto.tstore", ir)

    def test_continue_guard(self):
        ir = self.emit("continue_guard", "arith.cmpi", "arith.andi",
                       "arith.xori")
        self.assertEqual(ir.count("scf.if"), 1)
        self.assertIn("arith.cmpi eq", ir)
        self.assertIn("arith.andi", ir)
        self.assertIn("arith.xori", ir)
        self.assertTrue(any(
            text.startswith("pto.tload ") and any(k == "if" for k, _ in stack)
            for text, stack in _regions(ir)))

    def test_trailing_continue(self):
        ir = self.emit("trailing_continue", "arith.cmpi")
        self.assertIn("arith.cmpi eq", ir)
        self.assertEqual(ir.count("pto.tload"), 1)
        self.assertEqual(ir.count("pto.tstore"), 1)

    def test_clang_rejects(self):
        for name, message in [("static_assert_fail", "static assertion failed"),
                              ("auto_by_value", "deleted")]:
            with self.subTest(name=name):
                p = compile_fixture(SEM / "negative" / (name + ".cpp"))
                self.assertEqual(p.returncode, 1, p.stderr)
                self.assertEqual(p.stdout, "")
                self.assertIn(message, p.stderr)

    def test_rejections(self):
        cases = [
            ("return_in_loop", "unsupported return", "if (stop) return;"),
            ("selected_branch", "unsupported declaration", "int z = 1;"),
            ("const_auto_write", "cannot write through a const tile destination",
             "add_into<const V>"),
            ("scalar_mismatch", "unsupported scalar declaration",
             "const long count = write;"),
            ("unsupported_cond", "unsupported condition", "if (n)"),
            ("pointer_runtime_offset", "unsupported transfer", "a + n"),
            ("rowmode_guard", "row mode only supports runtime branches inside the loop",
             "if (h == 0) return;"),
            ("helper_const_store", "cannot write through a const tile destination",
             "store(dst, x, i)"),
            ("while_loop", "unsupported statement", "while (i < n)"),
            ("continue_loop", "unsupported statement", "continue;"),
            ("break_loop", "unsupported statement", "break;"),
            ("array_tile", "unsupported declaration", "VecTile<float, 16, 64> xs[2]"),
            ("derived_tile", "unsupported declaration", "MyTile x;"),
            ("throw_expr", "unsupported statement", "throw 1;"),
            ("new_expr", "unsupported declaration", "int *p = new int;"),
            ("explicit_const_load", "cannot write through a const tile destination",
             "load<const T>"),
            ("explicit_const_store", "cannot write through a const tile destination",
             "store<T, const float>"),
            ("explicit_volatile", "volatile destination", "load<volatile T>"),
            ("protected_div", "unsupported condition", "n / d > 0"),
            ("ternary_div", "unsupported scalar declaration", "const long q ="),
            ("nested_block_guard", "unsupported return", "if (n == 0) return;"),
            ("continue_loop", "unsupported statement", "continue;"),
            ("nonvoid_helper", "unsupported call", "helper();"),
            ("aggregate", "unsupported declaration", "Pair p;"),
            ("trailing_continue_effect", "unsupported continue guard condition",
             "if (flush(c, x, i)) continue;"),
            ("div_neg_one", "unsupported condition", "d / -1 > 0"),
        ]
        for name, message, anchor in cases:
            with self.subTest(name=name):
                self.reject(name, message, anchor)


if __name__ == "__main__":
    unittest.main()
