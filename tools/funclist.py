# SPDX-License-Identifier: GPL-3.0-or-later
"""Read and write the function lists in decomp/functions/*.tsv. Standard library only."""
import os

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

BINARIES = {
    "icb":    ("data/icb/engine/linc/engine.exe",      "d827dadb2052e434f0ee30d2abfa3949", "decomp/functions/icb_engine.tsv"),
    "ed":     ("data/eldorado/engine/linc/engine.exe", "adba890a29957882d193a6f766343113", "decomp/functions/ed_engine.tsv"),
    "gfxlib": ("data/icb/engine/linc/gfxlib.dll",      "a891d746934846c55018361a639cae0b", "decomp/functions/gfxlib.tsv"),
}

COLUMNS = ["addr", "size", "kind", "status", "name", "match", "src", "hint"]
KEEP = ["kind", "status", "name", "match", "src"]   # hand-edited columns, kept on every refresh


def key_for_md5(md5):
    for key, (_, m, _) in BINARIES.items():
        if m == md5.lower():
            return key
    return None


def read_header(path):
    if not os.path.exists(path):
        return []
    return [l[2:].rstrip("\n") for l in open(path, encoding="utf-8") if l.startswith("# ")]


def read_tsv(path):
    """Rows keyed by address (int)."""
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
            out.write("\t".join(rows[a].get(c, "").replace("\t", " ") for c in COLUMNS) + "\n")
