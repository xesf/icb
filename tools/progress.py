#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Report how much of the original code has been reversed, from decomp/functions/*.tsv.

Only kind=game functions count. The C runtime and import thunks are not
reversed, because the port uses the host's libc and platform layer.
Functions with status=skip (DirectX glue, debug-only code and so on) are left
out of the total.

  done      status reversed or verified
  verified  status verified (checked against the original running)

El Dorado shares most of its code with In Cold Blood, so it also reports
"covered": ED functions that are done themselves, or whose ICB match is done
(they still need a check against ED). "engine" counts the work as one
codebase: every ICB function, plus the ED functions with no ICB match.

Usage: tools/progress.py [--write]   (--write also updates docs/PROGRESS.md)
"""
import os, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LISTS = [("In Cold Blood engine.exe", "icb", "decomp/functions/icb_engine.tsv"),
         ("El Dorado engine.exe", "ed", "decomp/functions/ed_engine.tsv"),
         ("gfxlib.dll (both games)", "gfxlib", "decomp/functions/gfxlib.tsv")]
DONE = ("reversed", "verified")
STATUSES = ("todo", "named", "reversed", "verified", "skip")


def load(path):
    rows, cols = [], None
    for line in open(os.path.join(ROOT, path), encoding="utf-8"):
        if line.startswith("#") or not line.strip():
            continue
        cells = line.rstrip("\n").split("\t")
        if cols is None:
            cols = cells
            continue
        r = dict(zip(cols, cells + [""] * (len(cols) - len(cells))))
        r["addr_i"] = int(r["addr"], 16)
        r["size_i"] = int(r["size"] or 0)
        rows.append(r)
    return [r for r in rows if r["kind"] == "game"]


def pct(a, b):
    return "%5.1f%%" % (100.0 * a / b) if b else "    -"


def tally(rows):
    live = [r for r in rows if r["status"] != "skip"]
    n, b = len(live), sum(r["size_i"] for r in live)
    done = [r for r in live if r["status"] in DONE]
    ver = [r for r in live if r["status"] == "verified"]
    counts = {s: sum(1 for r in rows if r["status"] == s) for s in STATUSES}
    return {"n": n, "bytes": b, "done": len(done), "done_b": sum(r["size_i"] for r in done),
            "ver": len(ver), "ver_b": sum(r["size_i"] for r in ver), "counts": counts}


def main():
    data = {key: load(path) for _, key, path in LISTS if os.path.exists(os.path.join(ROOT, path))}
    lines = ["| Binary | Functions | Done | Done (bytes) | Verified | todo / named / reversed / verified / skip |",
             "|---|---:|---:|---:|---:|---|"]
    for title, key, _ in LISTS:
        if key not in data:
            continue
        t = tally(data[key])
        c = t["counts"]
        lines.append("| %s | %d | %d (%s) | %s | %d (%s) | %d / %d / %d / %d / %d |" % (
            title, t["n"], t["done"], pct(t["done"], t["n"]).strip(), pct(t["done_b"], t["bytes"]).strip(),
            t["ver"], pct(t["ver"], t["n"]).strip(),
            c["todo"], c["named"], c["reversed"], c["verified"], c["skip"]))

    extra = []
    if "icb" in data and "ed" in data:
        icb_by = {r["addr_i"]: r for r in data["icb"]}
        ed = [r for r in data["ed"] if r["status"] != "skip"]
        def icb_of(r):
            m = r["match"].lstrip("~")
            return icb_by.get(int(m, 16)) if m and m != "new" else None
        sure = sum(1 for r in ed if r["match"] and not r["match"].startswith("~") and r["match"] != "new")
        guess = sum(1 for r in ed if r["match"].startswith("~"))
        new = sum(1 for r in ed if r["match"] == "new")
        covered = [r for r in ed if r["status"] in DONE or (icb_of(r) and icb_of(r)["status"] in DONE)]
        ed_only = [r for r in ed if not icb_of(r)]
        engine_n = tally(data["icb"])["n"] + len(ed_only) + (tally(data["gfxlib"])["n"] if "gfxlib" in data else 0)
        engine_done = (tally(data["icb"])["done"] + sum(1 for r in ed_only if r["status"] in DONE)
                       + (tally(data["gfxlib"])["done"] if "gfxlib" in data else 0))
        extra = [
            "",
            "El Dorado against In Cold Blood: %d matched, %d guessed (`~`), %d ED-only, %d not yet classified." % (
                sure, guess, new, len(ed) - sure - guess - new),
            "",
            "- ED covered (done, or matched to a done ICB function): %d of %d (%s)" % (
                len(covered), len(ed), pct(len(covered), len(ed)).strip()),
            "- Whole engine (ICB + ED functions without an ICB match + gfxlib): %d of %d (%s)" % (
                engine_done, engine_n, pct(engine_done, engine_n).strip()),
        ]

    report = "\n".join(lines + extra)
    print(report)
    if "--write" in sys.argv:
        out = os.path.join(ROOT, "docs/PROGRESS.md")
        os.makedirs(os.path.dirname(out), exist_ok=True)
        with open(out, "w", encoding="utf-8") as f:
            f.write("# Reversing progress\n\n"
                    "Generated by `tools/progress.py --write` from `decomp/functions/*.tsv`. "
                    "Only game code counts; the C runtime and import thunks do not.\n\n")
            f.write(report + "\n")


if __name__ == "__main__":
    main()
