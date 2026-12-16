#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Structural SSA check for e2e/residual.cpp generated PTO IR.

Follows operand definitions rather than SSA or block names. Run on a .pto
file (or '-' for stdin). Rejects operations outside the expected three-input
residual chain so a weakened translation cannot pass on a few mnemonic names.
"""
import re
import sys

SSA = r"%[\w.$-]+"


def _const(line):
    m = re.fullmatch(r"(%[\w.$-]+) = arith\.constant (-?\d+) : index", line)
    if not m:
        return None
    return m.group(1), int(m.group(2))


def check(ir):
    if not __debug__:
        raise RuntimeError('IR checker requires Python assertions; disable -O/PYTHONOPTIMIZE')
    assert 'pto.target_arch = "a5"' in ir, "target_arch a5 missing"
    assert "pto.entry" in ir and "kernel_kind<vector>" in ir
    assert "func.call" not in ir
    sig = re.search(r"func\.func\s+@residual\s*\(([^)]*)\)", ir)
    assert sig, "missing residual kernel"
    params = re.findall(SSA, sig.group(1))
    types = [t.strip() for t in re.findall(r":\s*([^,)]+)", sig.group(1))]
    assert len(params) == 5, params
    assert types == ["!pto.ptr<f32>"] * 4 + ["index"], types

    tile_alias = re.search(
        r"(![\w$]+) = !pto\.tile_buf<vec, 16x64xf32, valid=\?x\?>", ir)
    part_alias = re.search(
        r"(![\w$]+) = !pto\.partition_tensor_view<\?x64xf32>", ir)
    glob_alias = re.search(
        r"(![\w$]+) = !pto\.tensor_view<\?x\?xf32>", ir)
    assert tile_alias and part_alias and glob_alias, "expected dynamic-row types"
    V, P, G = tile_alias.group(1), part_alias.group(1), glob_alias.group(1)

    consts = {}
    views = {}
    allocs = set()
    parts = {}
    loads = {}
    binary = {}
    stores = {}
    loop = remaining = valid = None
    step_name = None
    closed = False

    def need_const(name, value):
        assert consts.get(name) == value, (name, consts.get(name), value)

    for raw in ir.splitlines():
        line = raw.strip()
        if line == '}' and loop is not None:
            closed = True
        if not line or line.startswith(("module ", "//", "return", "}", "!", "func.func ")):
            continue
        assert not closed, 'unexpected operation after loop'
        c = _const(line)
        if c:
            consts[c[0]] = c[1]
            continue
        m = re.fullmatch(
            r"(%[\w.$-]+) = pto\.make_tensor_view (%[\w.$-]+), shape = "
            r"\[(%[\w.$-]+), (%[\w.$-]+)\], strides = \[(%[\w.$-]+), (%[\w.$-]+)\] : " + re.escape(G),
            line)
        if m:
            v, base, h, w, st, unit = m.groups()
            assert base in params[:4], "view base not a float* kernel parameter"
            assert base not in views.values(), "duplicate view for one pointer"
            need_const(w, 64)
            need_const(st, 64)
            need_const(unit, 1)
            assert h == params[4], "view height must be runtime height"
            views[v] = base
            continue
        m = re.fullmatch(
            r"scf\.for (%[\w.$-]+) = (%[\w.$-]+) to (%[\w.$-]+) step (%[\w.$-]+) \{",
            line)
        if m:
            iv, lo, hi, step = m.groups()
            assert loop is None, "expected exactly one loop"
            need_const(lo, 0)
            need_const(step, 16)
            assert hi == params[4], "loop bound must be height"
            loop = iv
            step_name = step
            continue
        if "arith.subi" in line:
            m = re.fullmatch(
                r"(%[\w.$-]+) = arith\.subi (%[\w.$-]+), (%[\w.$-]+) : index", line)
            assert m, line
            assert m.group(2) == params[4] and m.group(3) == loop, "remaining = height - iv"
            assert remaining is None, "duplicate remaining computation"
            remaining = m.group(1)
            continue
        if "arith.minui" in line:
            m = re.fullmatch(
                r"(%[\w.$-]+) = arith\.minui (%[\w.$-]+), (%[\w.$-]+) : index", line)
            assert m, line
            assert m.group(2) == remaining and m.group(3) == step_name, "valid = min(remaining, step)"
            assert consts.get(step_name) == 16, "step must be 16"
            assert valid is None, "duplicate valid-row computation"
            valid = m.group(1)
            continue
        if "pto.alloc_tile" in line:
            m = re.fullmatch(
                r"(%[\w.$-]+) = pto\.alloc_tile valid_row = (%[\w.$-]+) valid_col = (%[\w.$-]+) : " + re.escape(V),
                line)
            assert m, line
            t, vr, vc = m.groups()
            assert remaining is not None and valid is not None, "allocation must follow valid row computation"
            assert vr == valid, "valid_row must be the computed valid extent"
            need_const(vc, 64)
            assert t not in allocs, "duplicate tile allocation"
            allocs.add(t)
            continue
        if "pto.partition_view" in line:
            m = re.fullmatch(
                r"(%[\w.$-]+) = pto\.partition_view (%[\w.$-]+), offsets = "
                r"\[(%[\w.$-]+), (%[\w.$-]+)\], sizes = \[(%[\w.$-]+), (%[\w.$-]+)\] : " + re.escape(G) + " -> " + re.escape(P),
                line)
            assert m, line
            p, view, off, z, rows, cols = m.groups()
            assert view in views, "partition of unknown view"
            assert off == loop and consts.get(z) == 0, "row offset = iv, col offset = 0"
            assert rows == valid, "partition rows must be valid extent"
            need_const(cols, 64)
            parts[p] = views[view]
            continue
        if "pto.tload" in line:
            m = re.fullmatch(
                r"pto\.tload ins\((%[\w.$-]+) : " + re.escape(P) + r"\) outs\((%[\w.$-]+) : " + re.escape(V) + r"\)", line)
            assert m, line
            p, t = m.groups()
            assert p in parts and t in allocs and t not in loads, "load of unknown/duplicate tile or view"
            loads[t] = parts[p]
            continue
        if "pto.tadd" in line or "pto.tsub" in line:
            m = re.fullmatch(
                r"pto\.t(add|sub) ins\((%[\w.$-]+), (%[\w.$-]+) : " + re.escape(V) + ", " + re.escape(V) + r"\) outs\((%[\w.$-]+) : " + re.escape(V) + r"\)", line)
            assert m, line
            kind, a, b, d = m.groups()
            assert a in allocs and b in allocs and d in allocs, "binary on unknown tile"
            assert {a, b} <= loads.keys() | binary.keys(), 'use before definition'
            assert d not in loads and d not in binary, "destination must be a fresh handle"
            binary[d] = (kind, a, b)
            continue
        if "pto.tstore" in line:
            m = re.fullmatch(
                r"pto\.tstore ins\((%[\w.$-]+) : " + re.escape(V) + r"\) outs\((%[\w.$-]+) : " + re.escape(P) + r"\)", line)
            assert m, line
            t, p = m.groups()
            assert t in binary and p in parts and t not in stores, "store of unknown or undefined result"
            stores[t] = parts[p]
            continue
        raise AssertionError("unexpected IR line: " + line)

    assert closed and remaining is not None and valid is not None, "loop not lowered"
    assert len(views) == 4 and set(views.values()) == set(params[:4]), views
    assert len(parts) == 4, parts
    assert len(allocs) == 5, allocs
    assert len(loads) == 3 and len(binary) == 2 and len(stores) == 1, (loads, binary, stores)
    store_tile, store_base = next(iter(stores.items()))
    assert store_base == params[3], "store must target arg3"
    kind, sub_a, sub_b = binary[store_tile]
    assert kind == "sub", "stored tile must be the subtraction result"
    assert sub_b in loads and loads[sub_b] == params[2], "subtrahend must be loaded from arg2"
    assert sub_a in binary and binary[sub_a][0] == "add", "minuend must be the add result"
    _, add_a, add_b = binary[sub_a]
    assert {add_a, add_b} == set(loads) - {sub_b}, "add must consume the other two loaded tiles"
    assert {loads[add_a], loads[add_b]} == {params[0], params[1]}, "add operands must come from arg0 and arg1"
    assert set(loads.values()) == set(params[:3]), "loads must cover the three inputs"
    return True


def main(argv):
    path = argv[1] if len(argv) > 1 else "-"
    text = sys.stdin.read() if path == "-" else open(path).read()
    check(text)
    print("PASS residual IR: typed dynamic rows, row offsets, (arg0+arg1)-arg2 -> arg3")


if __name__ == "__main__":
    main(sys.argv)
