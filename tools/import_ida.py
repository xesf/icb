#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Merge an IDA export (tools/ida_export.py) into decomp/functions/*.tsv.

IDA's function boundaries replace the seeded ones. Nothing entered by hand is
lost. For an address already in a list, kind, status, name, match and src are
kept. An old address that IDA does not have as a function is dropped only if
nothing was entered for it; otherwise it stays, marked "gone?" in hint.

New information from IDA:
- size from IDA's function end
- kind crt for FLIRT library functions, thunk for thunks
- name from IDA, when it is user-given or a library name and ours is empty

Usage: tools/import_ida.py <export dir>   (the folder holding icb/, ed/, gfxlib/)
"""
import os, sys, time

from funclist import BINARIES, ROOT, read_header, read_tsv, write_tsv


def meta(path):
    out = {}
    for line in open(path, encoding="utf-8"):
        k, _, v = line.rstrip("\n").partition(" ")
        out[k] = v
    return out


def import_one(key, folder):
    _, md5, tsv = BINARIES[key]
    m = meta(os.path.join(folder, "meta.txt"))
    if m.get("md5", "").lower() != md5:
        sys.exit("%s: export is of md5 %s, expected %s" % (folder, m.get("md5"), md5))
    path = os.path.join(ROOT, tsv)
    old = read_tsv(path)
    rows = {}
    lines = open(os.path.join(folder, "funcs.tsv"), encoding="utf-8").read().splitlines()[1:]
    for line in lines:
        start, end, name, flags, _callers, _callees = line.split("\t")
        a, flags = int(start, 16), set(flags.split(",")) - {""}
        prev = old.get(a, {})
        kind = "crt" if "lib" in flags else "thunk" if "thunk" in flags else prev.get("kind") or "game"
        rows[a] = {
            "addr": "%08x" % a,
            "size": str(int(end, 16) - a),
            "kind": kind,
            "status": prev.get("status") or "todo",
            "name": prev.get("name") or (name if flags & {"user", "lib"} and not name.startswith("sub_") else ""),
            "match": prev.get("match", ""),
            "src": prev.get("src", ""),
            "hint": prev.get("hint", ""),
        }
    kept = dropped = 0
    for a, row in old.items():
        if a in rows:
            continue
        if row["status"] != "todo" or row["name"] or row["match"] or row["src"]:
            if not row["hint"].startswith("gone?"):
                row["hint"] = ("gone? " + row["hint"]).strip()
            rows[a] = row
            kept += 1
        else:
            dropped += 1
    header = [h for h in read_header(path) if not h.startswith(("Seeded by", "Boundaries from IDA"))]
    header.insert(1, "Boundaries from IDA %s, export of %s, imported %s." % (
        m.get("ida", "?"), m.get("exported", "?"), time.strftime("%Y-%m-%d")))
    write_tsv(path, header, rows)
    new = sum(1 for a in rows if a not in old)
    print("%-7s %d IDA functions: %d new starts, %d seeded starts dropped, %d kept as gone?" % (
        key, len(lines), new, dropped, kept))


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    for key in BINARIES:
        folder = os.path.join(sys.argv[1], key)
        if os.path.exists(os.path.join(folder, "funcs.tsv")):
            import_one(key, folder)


if __name__ == "__main__":
    main()
