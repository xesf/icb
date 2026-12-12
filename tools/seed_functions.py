#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Seed or refresh the function lists in decomp/functions/ from the original binaries.

This is a first pass made without IDA: a linear disassembly sweep that finds
function starts (direct call targets, the script opcode tables, vtables,
code addresses used as immediates, exports, the entry point). Sizes are the
distance to the next start, so they include padding. An IDA export
(tools/ida_export.py) gives exact boundaries and should replace this.

Re-running never loses work: for every address already in the list, the
columns status, name, match and src are kept as they are. A start that the
new pass no longer finds is kept and marked "gone?" in the hint column.

Needs: pefile, capstone (tools/requirements.txt). Tooling only, never the engine.

Usage: tools/seed_functions.py [icb|ed|gfxlib ...]
"""
import bisect, hashlib, os, re, struct, sys

import capstone
import pefile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

BINARIES = {
    "icb":    ("data/icb/engine/linc/engine.exe",      "d827dadb2052e434f0ee30d2abfa3949", "decomp/functions/icb_engine.tsv"),
    "ed":     ("data/eldorado/engine/linc/engine.exe", "adba890a29957882d193a6f766343113", "decomp/functions/ed_engine.tsv"),
    "gfxlib": ("data/icb/engine/linc/gfxlib.dll",      "a891d746934846c55018361a639cae0b", "decomp/functions/gfxlib.tsv"),
}

COLUMNS = ["addr", "size", "kind", "status", "name", "match", "src", "hint"]
KEEP = ["kind", "status", "name", "match", "src"]   # hand-edited columns kept on refresh

# Strings that only the MSVC C runtime references. The linker places library
# objects after the program's own objects, so the lowest function that
# references one of these marks the start of the runtime part of .text.
CRT_STRING = re.compile(
    r"^[a-z_0-9]+\.c$"                       # debug CRT source names (dbgheap.c, ...)
    r"|^R60\d\d\b|runtime error|Microsoft Visual C\+\+ Runtime Library"
    r"|<program name unknown>|_CrtDbgReport|^DOMAIN error|^SING error|^TLOSS error")


def cstring(pe, va):
    """Printable C string at va, or None."""
    try:
        data = pe.get_data(va - pe.OPTIONAL_HEADER.ImageBase, 256)
    except Exception:
        return None
    end = data.find(b"\0")
    if end < 4:
        return None
    s = data[:end]
    if not all(32 <= c < 127 or c in (9, 10, 13) for c in s):
        return None
    return s.decode("ascii").replace("\t", "\\t").replace("\n", "\\n").replace("\r", "\\r")


def sweep(pe):
    ib = pe.OPTIONAL_HEADER.ImageBase
    text = next(s for s in pe.sections if s.Name.startswith(b".text"))
    lo = ib + text.VirtualAddress
    code = text.get_data()[: text.Misc_VirtualSize]
    hi = lo + len(code)
    idata = [(ib + s.VirtualAddress, ib + s.VirtualAddress + s.Misc_VirtualSize)
             for s in pe.sections if s.Name.rstrip(b"\0") in (b".idata", b".rdata")]
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    md.detail = True
    insns = []   # (address, size, mnemonic, op_str, [imm/disp values])
    off = 0
    while off < len(code):
        progressed = False
        for i in md.disasm(code[off:], lo + off):
            progressed = True
            vals = []
            for op in i.operands:
                if op.type == capstone.x86.X86_OP_IMM:
                    vals.append(op.imm & 0xFFFFFFFF)
                elif op.type == capstone.x86.X86_OP_MEM and op.mem.base == 0 and op.mem.index == 0:
                    vals.append(op.mem.disp & 0xFFFFFFFF)
            insns.append((i.address, i.size, i.mnemonic, i.op_str, vals))
            off = i.address - lo + i.size
        if not progressed:
            off += 1
    return lo, hi, code, insns, idata


def find_starts(pe, lo, hi, insns):
    ib = pe.OPTIONAL_HEADER.ImageBase
    starts = {ib + pe.OPTIONAL_HEADER.AddressOfEntryPoint: "entry"}
    for a, sz, mn, ops, vals in insns:
        if mn == "call" and vals and lo <= vals[0] < hi:
            starts.setdefault(vals[0], "call")
        elif mn in ("push", "mov") and vals:
            for v in vals:
                if lo <= v < hi:
                    starts.setdefault(v, "imm")
    tables = []
    for s in pe.sections:
        name = s.Name.rstrip(b"\0")
        if name not in (b".data", b".rdata"):
            continue
        d = s.get_data()
        run = []
        for o in range(0, len(d) - 3, 4):
            v = struct.unpack_from("<I", d, o)[0]
            if lo <= v < hi:
                run.append(v)
                continue
            # Runs of 2 in .rdata are SEH scope-table entries (enclosing level,
            # filter, handler): both point inside a function, not at a start.
            if len(run) >= 100 or (name == b".rdata" and len(run) >= 3):
                tables.append((ib + s.VirtualAddress + o - 4 * len(run), list(run)))
            run = []
    for base, run in tables:
        tag = "optable" if len(run) >= 100 else "fntable"
        for idx, v in enumerate(run):
            starts.setdefault(v, "%s[%d]@%x" % (tag, idx, base))
    if hasattr(pe, "DIRECTORY_ENTRY_EXPORT"):
        for e in pe.DIRECTORY_ENTRY_EXPORT.symbols:
            starts[ib + e.address] = "export:" + (e.name or b"").decode()
    return starts, tables


def analyse(key):
    path, md5, _ = BINARIES[key]
    full = os.path.join(ROOT, path)
    raw = open(full, "rb").read()
    if hashlib.md5(raw).hexdigest() != md5:
        sys.exit("%s: unexpected MD5, not the binary this list was made from" % path)
    pe = pefile.PE(data=raw)
    lo, hi, code, insns, idata = sweep(pe)
    starts, tables = find_starts(pe, lo, hi, insns)
    addrs = sorted(a for a in starts if lo <= a < hi)

    funcs = {}
    for n, a in enumerate(addrs):
        end = addrs[n + 1] if n + 1 < len(addrs) else hi
        funcs[a] = {"addr": a, "size": end - a, "why": starts[a], "strings": []}

    # import thunks: jmp dword ptr [iat]
    by_addr = {i[0]: i for i in insns}
    for a, f in funcs.items():
        i = by_addr.get(a)
        if i and i[2] == "jmp" and i[4] and any(l <= i[4][0] < h for l, h in idata) and "[" in i[3]:
            f["thunk"] = True

    # strings referenced by each function
    for a, sz, mn, ops, vals in insns:
        n = bisect.bisect_right(addrs, a) - 1
        if n < 0:
            continue
        f = funcs[addrs[n]]
        for v in vals:
            if not (lo <= v < hi):
                s = cstring(pe, v)
                if s and s not in f["strings"]:
                    f["strings"].append(s)

    # The entry point is the runtime's startup code, so the runtime starts at or before it.
    entry = pe.OPTIONAL_HEADER.ImageBase + pe.OPTIONAL_HEADER.AddressOfEntryPoint
    crt_start = min([a for a, f in funcs.items() if any(CRT_STRING.search(s) for s in f["strings"])] + [entry])
    for a, f in funcs.items():
        if f.get("thunk"):
            f["kind"] = "thunk"
        elif a >= crt_start:
            f["kind"] = "crt"
        else:
            f["kind"] = "game"
        if f["why"].startswith("export:"):
            f["name"] = f["why"][7:]
    if key == "gfxlib":
        # A DLL's entry point is DllMain startup code, so rely on the string markers only.
        crt_start = min([a for a, f in funcs.items() if any(CRT_STRING.search(s) for s in f["strings"])] + [hi])
        for a, f in funcs.items():
            f["kind"] = "thunk" if f.get("thunk") else ("crt" if a >= crt_start else "game")
    return funcs, tables, crt_start, lo, hi


def hint(f):
    s = next((s for s in f["strings"] if len(s) >= 8), f["strings"][0] if f["strings"] else "")
    h = s[:90]
    if f["why"] not in ("call", "imm"):
        h = (f["why"] + " " + h).strip()
    return h.replace("\t", " ")


def read_tsv(path):
    rows = {}
    if not os.path.exists(path):
        return rows
    for line in open(path, encoding="utf-8"):
        if line.startswith("#") or not line.strip():
            continue
        cells = line.rstrip("\n").split("\t")
        if cells[0] == "addr":
            continue
        row = dict(zip(COLUMNS, cells + [""] * (len(COLUMNS) - len(cells))))
        rows[int(row["addr"], 16)] = row
    return rows


def write_tsv(path, header, rows):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8") as out:
        for h in header:
            out.write("# " + h + "\n")
        out.write("\t".join(COLUMNS) + "\n")
        for a in sorted(rows):
            out.write("\t".join(rows[a].get(c, "") for c in COLUMNS) + "\n")


def seed(key):
    path, md5, tsv = BINARIES[key]
    funcs, tables, crt_start, lo, hi = analyse(key)
    out_path = os.path.join(ROOT, tsv)
    old = read_tsv(out_path)
    rows = {}
    for a, f in funcs.items():
        row = {"addr": "%08x" % a, "size": str(f["size"]), "kind": f["kind"], "status": "todo",
               "name": f.get("name", ""), "match": "", "src": "", "hint": hint(f)}
        if a in old:
            for c in KEEP:
                if old[a].get(c):
                    row[c] = old[a][c]
        rows[a] = row
    for a, row in old.items():
        if a not in rows:
            row["hint"] = ("gone? " + row.get("hint", "")).strip()
            rows[a] = row
    header = [
        "%s  md5 %s  .text %08x-%08x" % (path, md5, lo, hi),
        "Seeded by tools/seed_functions.py (no IDA): starts are approximate, size runs to the next start.",
        "runtime (crt) starts at %08x; tables: %s" % (crt_start, ", ".join("%x x%d" % (b, len(r)) for b, r in tables)),
        "status: todo | named | reversed | verified | skip    kind: game | crt | thunk | lib",
        "match (ED only): ICB address of the same function, ~addr = automatic guess, new = ED only",
    ]
    write_tsv(out_path, header, rows)
    kinds = {}
    for r in rows.values():
        kinds[r["kind"]] = kinds.get(r["kind"], 0) + 1
    print("%-7s %5d functions %s -> %s" % (key, len(rows), kinds, tsv))
    return funcs


def auto_match(icb, ed):
    """Mark ED functions whose referenced strings are identical to exactly one ICB function."""
    def index(funcs):
        idx = {}
        for a, f in funcs.items():
            if f["kind"] == "game" and f["strings"]:
                idx.setdefault(tuple(sorted(f["strings"])), []).append(a)
        return {k: v[0] for k, v in idx.items() if len(v) == 1}
    i_idx, e_idx = index(icb), index(ed)
    path = os.path.join(ROOT, BINARIES["ed"][2])
    rows = read_tsv(path)
    n = 0
    for k, ea in e_idx.items():
        if k in i_idx and ea in rows and not rows[ea]["match"]:
            rows[ea]["match"] = "~%08x" % i_idx[k]
            n += 1
    header = [l[2:].rstrip("\n") for l in open(path, encoding="utf-8") if l.startswith("# ")]
    write_tsv(path, header, rows)
    print("ed      %d functions auto-matched to ICB by identical string references" % n)


def main():
    keys = sys.argv[1:] or list(BINARIES)
    done = {k: seed(k) for k in keys}
    if "icb" in done and "ed" in done:
        auto_match(done["icb"], done["ed"])


if __name__ == "__main__":
    main()
