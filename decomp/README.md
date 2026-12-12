# decomp: function records for the original binaries

`functions/` holds one list per original binary, with one line for each
function in it. These lists record what has been reversed and what is left.

| File | Binary | MD5 |
|---|---|---|
| `functions/icb_engine.tsv` | In Cold Blood `engine/linc/engine.exe` (GOG) | `d827dadb2052e434f0ee30d2abfa3949` |
| `functions/ed_engine.tsv` | El Dorado `engine/linc/engine.exe` (CD) | `adba890a29957882d193a6f766343113` |
| `functions/gfxlib.tsv` | `gfxlib.dll`, the same file in both games | `a891d746934846c55018361a639cae0b` |

## Columns

Tab-separated. Lines starting with `#` are comments.

| Column | Meaning |
|---|---|
| `addr` | Start address (hex, image base included). |
| `size` | Size in bytes. Approximate until IDA boundaries are imported (see below). |
| `kind` | `game` (counted), `crt` (MSVC runtime), `thunk` (import jump), `lib` (other linked library). Only `game` counts toward progress. |
| `status` | See below. |
| `name` | The name we use, normally the one given in IDA. Use `Class_Method` for C++ methods, for example `res_man_Res_open`. |
| `match` | ED only: the ICB address of the same function. `~addr` is an automatic guess, still unchecked. `new` means the function exists only in ED. |
| `src` | Where our C code is: `src/core/resman.c:resman_open`. |
| `hint` | Generated: how the start was found (`optable[n]`, `fntable`, `entry`, `export:`) and the first string it references. |

## Status

| Status | Meaning |
|---|---|
| `todo` | Nothing done yet. |
| `named` | Understood and named in IDA, no C code yet. |
| `reversed` | Reimplemented in C99. `src` points to it. |
| `verified` | Reimplemented, and checked against the original running (trace, pixel diff, or behaviour). |
| `skip` | Not needed in the port: DirectDraw/DirectSound glue, PSX leftovers, debug-only code. Left out of the totals. Give the reason in `hint`. |

Rules:
- Every C function made from an original function carries the address in a
  comment, `/* ICB 0x4123a0, ED 0x41f7c0 */`. The list line gets `src`.
- Update the list in the same commit as the code.
- When an ED function is checked against its ICB match, drop the `~`. If it
  differs, it gets its own `src` (or a game switch in the shared code).

## Progress

```
python3 tools/progress.py          # print
python3 tools/progress.py --write  # also update docs/PROGRESS.md
```

"Done" counts `reversed` and `verified`, as a share of all `game` functions
that are not `skip`, both by count and by bytes. For El Dorado the report also
gives "covered": ED functions that are done, or whose ICB match is done.

## Where the lists come from

`tools/seed_functions.py` made the first lists without IDA. It does a linear
disassembly sweep and takes as starts the call targets, the script opcode
tables (ICB `0x4c69d8` ×419, ED `0x4b3e88` ×357), code addresses used as
immediates, exports and the entry point. The runtime boundary is the lowest
function that references an MSVC runtime string, capped at the entry point.
ED's release runtime has fewer such strings, so some ED runtime functions are
still marked `game` until FLIRT sorts them out. The ED↔ICB `~` guesses pair
functions that reference exactly the same set of strings.

## Refreshing from IDA

IDA Free 9.1 runs on the other laptop. Its home folder is mounted here as
`/Volumes/xesf`, and `~/icb-ida/` on that laptop is the exchange folder:

```
~/icb-ida/bin/            the three binaries (icb_engine.exe, ed_engine.exe, gfxlib.dll)
~/icb-ida/ida_export.py   copy of tools/ida_export.py
~/icb-ida/INSTRUCTIONS.md the steps for the Claude session on that laptop
~/icb-ida/out/<key>/      the export: meta.txt, funcs.tsv, hexrays/*.c, asm/*.asm
```

Then, on this machine:

```
rsync -a /Volumes/xesf/icb-ida/out/ decomp/ida/   # pseudocode stays local (ignored by git)
python3 tools/import_ida.py decomp/ida            # exact boundaries into the lists
python3 tools/progress.py --write
```

If `ida_export.py` cannot run, IDA's whole-file dumps work too: File >
Produce file > Create C file and Create ASM file, saved as `<key>.c` and
`<key>.asm` (`icb`, `ed`, `gfxlib`). Then:

```
mkdir -p decomp/ida/dumps && cp <the dumps> decomp/ida/dumps/
python3 tools/import_ida_dump.py decomp/ida/dumps decomp/ida   # split per function
python3 tools/import_ida.py decomp/ida
python3 tools/progress.py --write
```

The dumps leave out FLIRT library functions, so the seeded runtime starts are
kept. `SEH_xxxxxx` procs (the `__except` funclets of `sub_xxxxxx`) are not
listed as functions.

`decomp/ida/` is in `.gitignore`. Pseudocode of the original binaries is
working material and is not published. Only the function lists are
committed.

Re-running the seed, or importing from IDA later, keeps `kind`, `status`,
`name`, `match` and `src` for every known address. Addresses that disappear
are kept, with `gone?` in `hint`, so nothing is lost silently.

```
python3 -m venv .venv && .venv/bin/pip install -r tools/requirements.txt
.venv/bin/python tools/seed_functions.py            # all three binaries
```

## Names and opcode tables

```
python3 tools/name_from_strings.py decomp/ida --write   # names from fn_xxx / Class::Method texts
python3 tools/opcodes.py                                # decomp/<game>_opcodes.txt, src/script/opnames.c
```

`name_from_strings.py` fills only empty names and leaves the status alone.
Run `opcodes.py` again after naming opcode functions, so that the
disassembler (`icbtool script`) prints the new names.
