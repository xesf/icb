# SPDX-License-Identifier: GPL-3.0-or-later
"""IDAPython: export the functions of the open database for tools/import_ida.py.

Run inside IDA (File > Script file...) after loading one of the original
binaries (In Cold Blood or El Dorado engine.exe, or gfxlib.dll). It also
runs in batch mode, if your IDA edition has it:

    idat -A -S"/path/to/tools/ida_export.py /path/to/out" engine.exe

Output, in <out>/<icb|ed|gfxlib>/ (default <out> = folder of the database):

    meta.txt     input MD5, IDA version, whether the decompiler was used
    funcs.tsv    start, end, name, flags (lib, thunk, user-named), callers, callees
    hexrays/     <addr>_<name>.c  pseudocode, one file per function
    asm/         <addr>_<name>.asm  listing, when pseudocode fails or is off

Files already written are skipped, so an interrupted run resumes where it
stopped. Delete a file to export that function again, for example after
renaming in IDA.

Environment switches:
    ICB_EXPORT_ASM=1     write the asm listing for every function too
    ICB_EXPORT_LIB=1     also decompile library (FLIRT) functions and thunks
    ICB_EXPORT_ONLY=a,b  only these addresses (hex), for a quick refresh

Uses the IDA 7.4+ / 8 / 9 Python 3 API.
"""
import os, re, sys, time

import ida_auto, ida_bytes, ida_funcs, ida_kernwin, ida_lines, ida_nalt, ida_name, idautils, idc

KNOWN = {
    "d827dadb2052e434f0ee30d2abfa3949": "icb",
    "adba890a29957882d193a6f766343113": "ed",
    "a891d746934846c55018361a639cae0b": "gfxlib",
}


def batch():
    try:
        return bool(ida_kernwin.cvar.batch)
    except Exception:
        return len(getattr(idc, "ARGV", [])) > 1


def out_root():
    args = getattr(idc, "ARGV", [])
    if len(args) > 1 and args[1]:
        return args[1]
    if not batch():
        picked = ida_kernwin.ask_str(os.path.dirname(idc.get_idb_path()), 0, "Export folder")
        if picked:
            return picked
    return os.path.dirname(idc.get_idb_path())


def safe(name):
    return re.sub(r"[^A-Za-z0-9_.@$-]", "_", name)[:80]


def decompiler():
    try:
        import ida_hexrays
        if ida_hexrays.init_hexrays_plugin():
            return ida_hexrays
    except Exception:
        pass
    return None


def asm_listing(f):
    lines = []
    for ea in idautils.FuncItems(f.start_ea):
        text = ida_lines.tag_remove(idc.generate_disasm_line(ea, 0) or "")
        lines.append("%08x  %s" % (ea, text))
    return "\n".join(lines) + "\n"


def write(path, text):
    tmp = path + ".part"
    with open(tmp, "w", encoding="utf-8") as fh:
        fh.write(text)
    os.replace(tmp, path)


def main():
    ida_auto.auto_wait()
    md5 = ida_nalt.retrieve_input_file_md5()
    md5 = md5.hex() if isinstance(md5, bytes) else str(md5).lower()
    key = KNOWN.get(md5, "unknown_" + md5[:8])
    root = os.path.join(out_root(), key)
    for sub in ("hexrays", "asm"):
        os.makedirs(os.path.join(root, sub), exist_ok=True)

    hr = decompiler()
    want_asm = os.environ.get("ICB_EXPORT_ASM") == "1"
    want_lib = os.environ.get("ICB_EXPORT_LIB") == "1"
    only = {int(a, 16) for a in os.environ.get("ICB_EXPORT_ONLY", "").split(",") if a.strip()}

    write(os.path.join(root, "meta.txt"),
          "input %s\nmd5 %s\nkey %s\nida %s\ndecompiler %s\nexported %s\n" % (
              ida_nalt.get_root_filename(), md5, key, ida_kernwin.get_kernel_version(),
              "yes" if hr else "no", time.strftime("%Y-%m-%d %H:%M:%S")))

    rows = ["start\tend\tname\tflags\tcallers\tcallees"]
    funcs = [ida_funcs.get_func(ea) for ea in idautils.Functions()]
    done = failed = skipped = 0
    t0 = time.time()
    for n, f in enumerate(funcs):
        ea = f.start_ea
        name = ida_funcs.get_func_name(ea) or ("sub_%X" % ea)
        flags = []
        if f.flags & ida_funcs.FUNC_LIB:
            flags.append("lib")
        if f.flags & ida_funcs.FUNC_THUNK:
            flags.append("thunk")
        if ida_bytes.has_user_name(ida_bytes.get_flags(ea)):
            flags.append("user")
        callers = len({ida_funcs.get_func(x.frm).start_ea for x in idautils.XrefsTo(ea, 0)
                       if x.iscode and ida_funcs.get_func(x.frm)})
        callees = set()
        for item in idautils.FuncItems(ea):
            for x in idautils.XrefsFrom(item, 0):
                g = ida_funcs.get_func(x.to)
                if x.iscode and g and g.start_ea == x.to and x.to != ea:
                    callees.add(x.to)
        rows.append("%08x\t%08x\t%s\t%s\t%d\t%d" % (ea, f.end_ea, name, ",".join(flags), callers, len(callees)))

        if only and ea not in only:
            continue
        if ("lib" in flags or "thunk" in flags) and not want_lib:
            skipped += 1
            continue
        base = "%08x_%s" % (ea, safe(name))
        c_path = os.path.join(root, "hexrays", base + ".c")
        a_path = os.path.join(root, "asm", base + ".asm")
        need_asm = want_asm or not hr
        if hr and not os.path.exists(c_path):
            try:
                cf = hr.decompile(ea)
                write(c_path, "// %s %08x-%08x\n%s\n" % (key, ea, f.end_ea, str(cf)))
                done += 1
            except Exception as e:
                failed += 1
                need_asm = True
                write(c_path + ".err", "%s\n" % e)
        if need_asm and not os.path.exists(a_path):
            write(a_path, asm_listing(f))
        if n % 50 == 0:
            ida_kernwin.msg("ida_export: %d/%d functions, %.0fs\n" % (n, len(funcs), time.time() - t0))
            if not batch() and ida_kernwin.user_cancelled():
                break

    write(os.path.join(root, "funcs.tsv"), "\n".join(rows) + "\n")
    ida_kernwin.msg("ida_export: %s -> %s: %d functions, %d decompiled, %d failed, %d lib/thunk skipped\n" % (
        key, root, len(funcs), done, failed, skipped))
    if batch():
        import ida_pro
        ida_pro.qexit(0)


main()
