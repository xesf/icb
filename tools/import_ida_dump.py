#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Turn IDA "Produce file" dumps into the export layout of tools/ida_export.py.

When ida_export.py cannot run, IDA can still write one C file (File > Produce
file > Create C file) and one asm file (Create ASM file) per database. This
tool splits them per function and writes, for each binary:

    <out>/<key>/meta.txt     md5 of the binary in data/, source of the export
    <out>/<key>/funcs.tsv    start, end, name, flags, callers, callees
    <out>/<key>/hexrays/     <addr>_<name>.c, one per function in the C dump
    <out>/<key>/asm/         <addr>_<name>.asm, one per proc in the asm dump

tools/import_ida.py then reads <out> as usual.

Starts come from the "//----- (addr)" lines of the C dump and the procs of
the asm dump. IDA leaves library (FLIRT) functions out of both dumps, so
seeded starts in the runtime range are kept, to keep their neighbours from
swallowing them. Every start past the seed's runtime boundary is flagged lib.
SEH_xxxxxx procs are the __except funclets of sub_xxxxxx and are not listed:
their bytes count toward the function before them. An end is the next start,
minus trailing int3/nop padding read from the binary.

Usage: tools/import_ida_dump.py <dump dir> <out dir>
       (<dump dir> holds icb.c, icb.asm, ed.c, ed.asm, gfxlib.c, gfxlib.asm)
"""
import hashlib, os, re, struct, sys, time

from funclist import BINARIES, ROOT, read_header, read_tsv

C_HEAD = re.compile(r"^//----- \(([0-9A-F]{8})\) -+$")
C_NAME = re.compile(r"([A-Za-z_?@$][\w?@$]*)\s*\(")
PROC = re.compile(r"^(\S+)\s+proc\s+(near|far)\b")
ENDP = re.compile(r"^(\S+)\s+endp\b")
CALL = re.compile(r"\b(?:sub|SEH|j_sub)_([0-9A-F]{6,8})\b")
ADDR_NAME = re.compile(r"_([0-9A-F]{6,8})$")


def text_section(path):
    """(va, bytes) of the code section that holds the entry point."""
    data = open(path, "rb").read()
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    nsec, opt = struct.unpack_from("<H12xH", data, pe + 6)
    entry, base = struct.unpack_from("<I", data, pe + 24 + 16)[0], struct.unpack_from("<I", data, pe + 24 + 28)[0]
    for i in range(nsec):
        s = pe + 24 + opt + 40 * i
        vsize, va, rsize, raw = struct.unpack_from("<IIII", data, s + 8)
        if va <= entry < va + vsize:
            return base + va, data[raw:raw + min(vsize, rsize)]
    sys.exit("%s: no code section" % path)


def parse_c(path):
    """{addr: (name, text)} from a Hex-Rays C dump."""
    funcs, cur, buf = {}, None, []
    for line in open(path, encoding="utf-8", errors="replace"):
        m = C_HEAD.match(line.rstrip("\n"))
        if m or line.startswith("// ALL OK") or line.startswith("// Data declarations"):
            if cur is not None:
                funcs[cur] = buf
            cur, buf = (int(m.group(1), 16), []) if m else (None, [])
            continue
        if cur is not None:
            buf.append(line)
    if cur is not None:
        funcs[cur] = buf
    out = {}
    for a, lines in funcs.items():
        while lines and not lines[-1].strip():
            lines.pop()
        decl = next((l for l in lines if l.strip() and not l.startswith("//")), "")
        names = C_NAME.findall(decl.split("(")[0] + "(")
        out[a] = (names[-1] if names else "sub_%X" % a, "".join(lines) + "\n")
    return out


def parse_asm(path, c_names):
    """{addr: (name, text, thunk)} from an IDA asm dump. Addresses come from
    the name (sub_XXXXXX) or, for named procs, from the C dump."""
    by_name = {n: a for a, (n, _) in c_names.items()}
    procs, cur, buf, attrs = {}, None, [], []
    for line in open(path, encoding="utf-8", errors="replace"):
        line = line.rstrip("\n").lstrip("﻿")
        if cur is None:
            if line.startswith("; Attributes:"):
                attrs.append(line)
            m = PROC.match(line)
            if m:
                cur, buf = m.group(1), attrs + [line]
                attrs = []
            elif line.startswith("; ====="):
                attrs = []
            continue
        buf.append(line)
        m = ENDP.match(line)
        if m and m.group(1) == cur:
            n = ADDR_NAME.search(cur)
            # SEH_xxxxxx is the handler funclet of sub_xxxxxx, not at xxxxxx: skipped
            plain = cur[1:].split("@@")[0] if cur.startswith("?") else cur
            a = int(n.group(1), 16) if n and cur.startswith("sub_") else by_name.get(plain)
            if a is not None and not cur.startswith("SEH_"):
                procs[a] = (cur, "\n".join(buf) + "\n", any("thunk" in x for x in buf[:3]))
            cur = None
    return procs


def runtime_start(header):
    for h in header:
        m = re.search(r"runtime \(crt\) starts at ([0-9a-f]+)", h)
        if m:
            return int(m.group(1), 16)
    return None


def safe(name):
    return re.sub(r"[^A-Za-z0-9_.@$-]", "_", name)[:80]


def convert(key, dump, out):
    exe, md5, tsv = BINARIES[key]
    cpath, apath = os.path.join(dump, key + ".c"), os.path.join(dump, key + ".asm")
    if not os.path.exists(cpath):
        return
    exe = os.path.join(ROOT, exe)
    got = hashlib.md5(open(exe, "rb").read()).hexdigest()
    if got != md5:
        sys.exit("%s: md5 %s, expected %s" % (exe, got, md5))
    cfun = parse_c(cpath)
    procs = parse_asm(apath, cfun) if os.path.exists(apath) else {}
    tva, text = text_section(exe)
    tend = tva + len(text)

    names, flags = {}, {}
    for a, (n, _) in cfun.items():
        names[a] = n
    for a, (n, _, thunk) in procs.items():
        names.setdefault(a, n)
        if thunk:
            flags.setdefault(a, set()).add("thunk")
    seeded = read_tsv(os.path.join(ROOT, tsv))
    rt = runtime_start(read_header(os.path.join(ROOT, tsv)))
    lib = 0
    for a, row in seeded.items():
        if a not in names and rt is not None and a >= rt and row["kind"] in ("crt", "thunk"):
            names[a] = row["name"] or "sub_%X" % a
            flags[a] = {"lib"}
            lib += 1
    if rt is not None:   # past the seed's runtime boundary everything is MSVC runtime
        for a in names:
            if a >= rt:
                flags.setdefault(a, set()).add("lib")
    starts = sorted(a for a in names if tva <= a < tend)

    callees = {}
    for a in starts:
        body = cfun[a][1] if a in cfun else procs[a][1] if a in procs else ""
        callees[a] = sorted({int(x, 16) for x in CALL.findall(body)} - {a})
    callers = {}
    for a, cs in callees.items():
        for c in cs:
            callers.setdefault(c, []).append(a)

    folder = os.path.join(out, key)
    for sub in ("hexrays", "asm"):
        os.makedirs(os.path.join(folder, sub), exist_ok=True)
    with open(os.path.join(folder, "funcs.tsv"), "w", encoding="utf-8") as f:
        f.write("start\tend\tname\tflags\tcallers\tcallees\n")
        for i, a in enumerate(starts):
            end = starts[i + 1] if i + 1 < len(starts) else tend
            while end > a + 1 and text[end - 1 - tva] in (0xCC, 0x90):
                end -= 1
            f.write("%08x\t%08x\t%s\t%s\t%s\t%s\n" % (
                a, end, names[a], ",".join(sorted(flags.get(a, ()))),
                ",".join("%x" % c for c in callers.get(a, [])),
                ",".join("%x" % c for c in callees[a])))
    for a, (n, body) in cfun.items():
        with open(os.path.join(folder, "hexrays", "%08x_%s.c" % (a, safe(n))), "w", encoding="utf-8") as f:
            f.write("// %s %08x\n" % (n, a) + body)
    for a, (n, body, _) in procs.items():
        with open(os.path.join(folder, "asm", "%08x_%s.asm" % (a, safe(n))), "w", encoding="utf-8") as f:
            f.write(body)
    stamp = time.strftime("%Y-%m-%d", time.localtime(os.path.getmtime(cpath)))
    with open(os.path.join(folder, "meta.txt"), "w", encoding="utf-8") as f:
        f.write("md5 %s\nida IDA Free 9.1 (Produce file dumps)\nexported %s\n" % (md5, stamp))
    print("%-7s %d C functions, %d asm procs, %d runtime starts kept from the seed -> %d functions" % (
        key, len(cfun), len(procs), lib, len(starts)))


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    for key in BINARIES:
        convert(key, sys.argv[1], sys.argv[2])


if __name__ == "__main__":
    main()
