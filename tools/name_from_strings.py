#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Propose function names from the strings each function references.

Many engine functions print their own name in error and debug texts:
"fn_prop_set_to_last_frame object %s ...", "res_man::Res_open ...". This
reads the pseudocode split by tools/import_ida_dump.py (or written by
ida_export.py), resolves IDA's string labels (aFnPropSetToLas) through the
asm dump, and fills the empty `name` cells of decomp/functions/*.tsv.

A name is taken only when it is unambiguous:
- the function's strings name exactly one fn_xxx (script opcode handler) or
  one Class::Method (at the start of a text, or else written as a call
  "Class::Method(" anywhere in it), and
- no other function gets the same name.
Then each script opcode table entry (hint optable[n]) that only forwards to
one named fn_xxx function becomes op_fn_xxx.
Last, an El Dorado function with no match that has the same name as an In
Cold Blood function gets that address as an unchecked match (~addr).
Status is not changed: a name from a string is a guess until checked.

Usage: tools/name_from_strings.py <ida dir> [--write]
       (<ida dir> holds <key>/hexrays/ and dumps/<key>.asm)
"""
import glob, os, re, sys

from funclist import BINARIES, ROOT, read_header, read_tsv, write_tsv

LABEL = re.compile(r"^(a\w+)\s+db\s+'([^']*)")
REF = re.compile(r"\b(a[A-Z0-9]\w*)\b")
FN = re.compile(r"^(fn_[a-z0-9_]+)")
CALL = re.compile(r"\bsub_([0-9A-F]{6,8})\(")
METHOD = re.compile(r"^(?:[A-Za-z_]\w*\s+)?([A-Za-z_]\w*)::(~?[A-Za-z_]\w*)")
METHOD_ANYWHERE = re.compile(r"\b([A-Za-z_]\w*)::(~?[A-Za-z_]\w*)\(")


def strings(asm):
    out = {}
    for line in open(asm, encoding="utf-8", errors="replace"):
        m = LABEL.match(line)
        if m:
            out[m.group(1)] = m.group(2)
    return out


def guess(texts):
    fns = {m.group(1) for t in texts for m in [FN.match(t)] if m}
    if len(fns) == 1:
        return fns.pop()
    if fns:
        return None
    meths = {"%s_%s" % m.groups() for t in texts for m in [METHOD.match(t)] if m}
    if not meths:   # "... in _event_manager::CheckEventWaitingForObject()"
        meths = {"%s_%s" % m for t in texts for m in METHOD_ANYWHERE.findall(t)}
    return meths.pop() if len(meths) == 1 else None


def run(key, ida, write):
    asm = os.path.join(ida, "dumps", key + ".asm")
    files = glob.glob(os.path.join(ida, key, "hexrays", "*.c"))
    if not files or not os.path.exists(asm):
        return
    labels = strings(asm)
    found = {}
    for f in files:
        a = int(os.path.basename(f).split("_")[0], 16)
        texts = [labels[r] for r in set(REF.findall(open(f, encoding="utf-8").read())) if r in labels]
        n = guess(texts)
        if n:
            found.setdefault(n, []).append(a)
    path = os.path.join(ROOT, BINARIES[key][2])
    rows = read_tsv(path)
    taken = {r["name"] for r in rows.values() if r["name"]}
    named = clash = 0
    for n, addrs in sorted(found.items()):
        if len(addrs) > 1:
            clash += 1
            continue
        row = rows.get(addrs[0])
        if row and not row["name"] and n not in taken and row["kind"] == "game":
            row["name"] = n
            taken.add(n)
            named += 1
    ops = 0
    for a, row in rows.items():
        if row["name"] or "optable[" not in row["hint"]:
            continue
        f = glob.glob(os.path.join(ida, key, "hexrays", "%08x_*.c" % a))
        calls = set(CALL.findall(open(f[0], encoding="utf-8").read())) - {"%X" % a} if f else set()
        if len(calls) != 1:
            continue
        callee = rows.get(int(calls.pop(), 16), {}).get("name", "")
        m = re.search(r"(fn_\w+)$", callee)
        if m and "op_" + m.group(1) not in taken:
            row["name"] = "op_" + m.group(1)
            taken.add(row["name"])
            ops += 1
    print("%-7s %d opcode wrappers named" % (key, ops))
    print("%-7s %d names (%d fn_, %d methods), %d left out as ambiguous" % (
        key, named, sum(1 for n in found if n.startswith("fn_") and len(found[n]) == 1),
        sum(1 for n in found if not n.startswith("fn_") and len(found[n]) == 1), clash))
    if write:
        write_tsv(path, read_header(path), rows)


def match_by_name(write):
    ipath, epath = (os.path.join(ROOT, BINARIES[k][2]) for k in ("icb", "ed"))
    icb, ed = read_tsv(ipath), read_tsv(epath)
    by_name = {r["name"]: a for a, r in icb.items() if r["name"]}
    n = 0
    for row in ed.values():
        if row["name"] in by_name and not row["match"]:
            row["match"] = "~%08x" % by_name[row["name"]]
            n += 1
    print("ed      %d matches to ICB by name" % n)
    if write:
        write_tsv(epath, read_header(epath), ed)


def main():
    args = [a for a in sys.argv[1:] if a != "--write"]
    if len(args) != 1:
        sys.exit(__doc__)
    for key in BINARIES:
        run(key, args[0], "--write" in sys.argv)
    match_by_name("--write" in sys.argv)


if __name__ == "__main__":
    main()
