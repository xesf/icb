# In Cold Blood and El Dorado: engine analysis and reverse-engineering plan

Goal: one portable C99 engine, with no third-party dependencies, that runs
both Revolution Software games from their original PC data:

- **In Cold Blood** (ICB, 2000). The engine was written for this game.
- **Gold and Glory: The Road to El Dorado** (ED, 2000). A fork of the ICB engine.

Platform order: macOS first, then Linux (Steam Deck, Steam Machine), Windows
and Android. The platform layers from `../ecstatica/src/platforms/` are reused.

Licence: **GPL-3.0-or-later**, the same as `../ecstatica`, whose platform
layer is reused. The implementation comes from our own reverse engineering
of the original binaries (section 4).

---

## 1. What is in `data/`

| | In Cold Blood | El Dorado |
|---|---|---|
| Source | `setup_in_cold_blood_gog-1_(18468).exe` (GOG, Inno Setup) | `ED_CD.iso` (retail CD) |
| Unpacked to | `data/icb/` (innoextract) | `data/eldorado/` (7z) |
| Engine | `engine/linc/engine.exe` 837,632 B | `engine/linc/engine.exe` 756,224 B |
| Data size | 1.7 GB (`m/` 1.1 GB, `gmovies/` 347 MB) | 618 MB (`m/` 297 MB, `movies/` 126 MB) |

Both games use the same directory layout:

```
engine/linc/   engine.exe, gfxlib.dll, Bink DLL(s)
g/             g (global cluster), music.clu, samples.clu, speech.clu
m/<hash>/      mission/session clusters: <hash> + <hash>.sex + filelist.txt
c/<hash>/      character clusters (*.oft)
a/2dart        2D art cluster
gmovies/ movies/  Bink video (*.bik)
```

File and directory names are hashed. Every `.clu` and `g` file is a `CLU\0`
container, version/schema 2, in both games. The `filelist.txt` files hold the
unhashed names.

`data/` is in `.gitignore`. Do not commit game data.

---

## 2. The binaries

| | ICB `engine.exe` | ED `engine.exe` |
|---|---|---|
| PE timestamp | 2000-09-13 | 2000-11-10 |
| Compiler | MSVC 5.0, C++ | MSVC 5.0, C++ |
| Source path in asserts | `L:\cpp\px\engine\*.cpp` | `L:\cpp\ed\engine\*.cpp` |
| C runtime | **debug CRT** (`dbgheap.c`, `_CrtCheckMemory`, assert texts) | release CRT |
| `.text` | 0xA366B (223k insns, ~1,890 direct-call targets) | 0x9847B (208k insns, ~1,680 direct-call targets) |
| `.data` virtual size | 5.8 MB (static pools) | 6.1 MB |
| Script opcode table | `0x4C69D8`, **419** entries | `0x4B3E88`, **357** entries |
| Bink | GOG shim `BinkDLL.dll` (2009, VC8) → newer `binkw32.dll` | original `binkw32.dll` (2000-02) |
| Config | `engine\icb.ini` | `engine\eldorado.ini` |
| Imports | DDraw, DInput, DSound, WinMM joystick, GDI text | same |

**`gfxlib.dll` is byte-identical in both games** (MD5
`a891d746934846c55018361a639cae0b`, MSVC 6, 2000-08-07). It is Revolution's
software polygon rasterizer. It has 12 exports: flat, Gouraud, textured,
and colour-keyed polygons, plus texture registration. ICB imports 10 of them.
ED also imports the two `ColourKeyed` variants. The backdrop and z-buffer code
in the main executable is hand-written MMX. ED requires MMX ("Failed to detect
MMX Technology").

No PDB or symbol information ships with either game.

### C++ usage: "C with classes"

| Feature | Found | Consequence |
|---|---|---|
| RTTI | **No.** The only type descriptor is the CRT's own `.?AVtype_info@@`. | No class names or hierarchies to recover. |
| C++ exceptions | **No** (`__CxxFrameHandler`, `_CxxThrowException` absent). | No unwind tables. ED's "Exception in RefreshBackdrop" texts are Win32 SEH `__try` blocks. |
| Virtual functions | **Practically none.** The 2-entry code-pointer runs in `.rdata` are SEH scope tables (level, filter, handler), not vtables. There is one 5-entry function-pointer table (ICB `0x4a5720`, ED `0x49a728`). | Calls are direct. Function pointers are rare and easy to model. |
| Classes | **Yes.** `res_man::`, `_game_session::`, `_event_manager::`, `ClusterManager::`, `_vox_image::`, `_remora::`, `_surface_manager::`… | Non-virtual member functions, called `__thiscall` (`this` in `ecx`). |

So the engine is plain structs with methods attached. That suits a C
reimplementation (section 7).

---

## 3. ICB → ED differences, from the binaries

ED is ICB with features removed and added. Evidence comes from `strings` diffs
and the opcode tables:

**Removed in ED**
- Remora (the ICB PDA) and every `fn_remora_*` opcode. ED has a **map screen**
  in its place (`_map::SetUpMap`, `eldorado_map`, `map_locations`, 6 locations).
- Combat and death: guns, clips, partner AI (`chi`), `fn_set_evil`,
  shoot/strike overrides. "Gameover stub should be redundant for El Dorado as
  you can't die."
- Lifts and Sony door opcodes, VAG/XA music (PSX leftovers in ICB).
- Debug CRT.

**Added or changed in ED**
- **Resource manager**: per-file schema/ID checks ("Bad schema file", "Bad tag
  file"), URL and cluster hash verification, a different purge policy
  ("delete [age %d]"). The cluster container stays the same.
- **Camera and stage formats**: new schema numbers, schema checks on layer and
  prop files ("Camera Layer File is out of data").
- **Two playable characters**: Tulio and Miguel (`run_swap_player`,
  `fn_set_as_player`, `fn_follow_mega`).
- **Moods and idles**: `speak_set_mood`, `{angry,happy,sad,puzzled,upset,neutral}_stand_to_idleN`.
- **Dice mini-game** (`fn_start_dice_game`, "Invalid zaragozas turn", coin and dice sfx).
- Radial interaction, manual interact objects, link floors, icon combos,
  override poses, preload opcodes, mega height, stings (`fn_play_sting`).
- Colour-keyed polygons. Bink title screen (`images\pc\title_screen.bink`).
  `saves\EDgame%d.*` saves.

The opcode count falls from 419 to 357, and the indices are **not**
compatible. Each game needs its own table.

---

## 4. Approach and clean-implementation rules

The **original binaries are the source of truth**. Our code comes from our
own analysis: Hex-Rays output, disassembly, data-format research and runtime
observation. It is written fresh in C99.

**ScummVM (`../scummvm/engines/icb`, GPLv3, based on Revolution's source)**
- May be **read occasionally to understand** a subsystem or confirm a guess,
  for example what a format field means.
- **No code is copied or translated** from it: no functions, tables,
  struct definitions or headers. Anything we implement comes from the binary
  or the data. This is a project choice, not a licence constraint: the
  licences would be compatible.
- It can serve as a **runtime oracle**: run the game and compare screenshots
  and behaviour. That involves no code.

**Bink video.** The format itself imposes no licence. It is proprietary to
RAD Game Tools, and the licence comes from whatever code a decoder is taken
from. Two references are licence-compatible with GPL-3.0:
- **FFmpeg `bink.c`, `binkdsp.c`, `binkaudio.c`** (LGPL-2.1-or-later). This
  is the original, maintained implementation, and the preferred reference.
- ScummVM `video/bink_decoder.cpp` (GPLv3+), itself a port of FFmpeg. It is
  ScummVM's own code, not Revolution-derived. It is still in the "don't
  copy" rule above unless that rule is relaxed for non-engine code.

Keep the upstream copyright headers in our port, and note the origin in
`video/README`.

`LICENSE` holds the GPL-3.0 text. Every source file gets an
`SPDX-License-Identifier: GPL-3.0-or-later` header.

---

## 5. Strategy

1. **ICB first.** Reverse `engine.exe` (and `gfxlib.dll`) subsystem by
   subsystem with Hex-Rays, and reimplement each one in C99. Start from the
   data formats and work up.
2. **ED as a delta.** Cross-match ICB↔ED functions with BinDiff/Diaphora and
   with string and opcode anchors. Classify every ED function as *same*,
   *changed* or *new*. Only *changed* and *new* functions need new work.
   Expected: map, dice game, moods/idles, player swap, res_man and schema
   changes, colour key, and about 30 ED-only opcodes.
3. **One engine, two games.** A `game_t` descriptor is chosen at startup from
   the data files. It holds the opcode table, schema IDs, feature flags
   (`HAS_REMORA`, `HAS_MAP`, `CAN_DIE`), ini name and save prefix. Variant
   `#ifdef`s are not used. This is the same pattern as E1/E2 in `../ecstatica`.

### Verification oracles
- **Original executables** under Windows on the other laptop (or Wine).
  They are the reference for both games.
- **ScummVM** (built in `../scummvm`). Use it only as a runtime oracle on
  macOS for ICB: screenshots, behaviour and timing. Its ED support is
  incomplete.
- Use the `pixel-parity` skill for renderer work and `decomp` for function
  translation.

---

## 6. IDA workflow (the other laptop)

- **Live: `ida-pro-mcp`** (in `../ida-pro-mcp`). Run IDA on the other laptop
  with the MCP plugin listening on the LAN. Add it to Claude Code here. This is
  best for iterative work: rename, retype and re-decompile.
- **Batch export**: an IDAPython script that writes
  `decomp/ida/<game>/funcs.json` (address, size, name, xrefs, strings) and
  `decomp/ida/<game>/hexrays/<addr>_<name>.c`. Commit the dumps (text only)
  for offline work.

Bootstrapping the IDA databases, done once per binary:
1. Apply MSVC 5 CRT signatures (FLIRT), so that about 300 runtime functions
   drop out. In ICB the debug CRT assert texts help with this.
2. Name the opcode handlers through their own error strings
   (`fn_set_evil - object [%s]…`). Map the table slots by observing which
   opcode numbers the compiled scripts use. Record the result in
   `decomp/<game>_opcodes.txt`.
3. Name `Class::Method` functions from the `"Class::Method …"` format strings
   (about 130 per binary). Set `__thiscall` and create a struct per class.
   Grow the field layouts from Hex-Rays usage.
4. Check the few function-pointer tables by hand: the 5-entry table, and the
   SEH filters/handlers in ED.
5. Run the ICB↔ED cross-match. The result is the ED backlog.

---

## 7. Language: C99, not C++

The binaries use C++ only as "C with classes" (section 2), so C99 loses
nothing:

- `__thiscall` methods become `prefix_method(Type *self, …)`, for example
  `resman_open(ResMan *rm, …)`. This is also how Hex-Rays prints them.
- The few function-pointer tables stay function-pointer tables.
- There are no exceptions, no RTTI and practically no virtual calls to
  emulate. SEH `__try` blocks become plain error checks.
- Constructors of global objects become explicit `*_init()` calls in a fixed
  order. Find the real order in the CRT's `_initterm` table.
- Templates show up in the binary as duplicated near-identical functions
  (lists and arrays). Replace each family with one typed C helper.

Choosing C++ would only make Hex-Rays output look more familiar. In return it
would complicate building for 7 platforms, and it would not match the rest of
your codebases.

---

## 8. Target architecture

```
src/
  core/      memory pools, res_man, CLU clusters, hashing, ini, file I/O, handle mapping
  script/    script VM, opcode tables (icb_ops.c, ed_ops.c), global vars
  game/      session, objects, logic, megas, player, route/barriers/floors, interaction,
             partner AI + remora (ICB), map + dice (ED), inventory/icons, saves
  gfx/       software renderer: gfxlib polygon fillers (incl. colour-key), actor
             skinning/bones/shading/shadows, set backdrop + z, text, 2D UI
  audio/     clu sample/music/speech decode, fx/music/speech managers
  video/     Bink 1 decoder (video + audio), ported from FFmpeg LGPL-2.1+
  codecs/    JPEG baseline decoder (loading screens, thumbnails), WAV/ADPCM
  platform/  reused from ecstatica: macos.m, linux.c, windows.c, android.c,
             mixer.c, screen.c, threads.c, touch_controls.c
tools/       icbtool: list/extract CLU, dump scripts, render cameras/actors
decomp/      function records per binary (progress), IDA exports, opcode maps, notes
docs/formats/ one page per file format
```

Rules:
- C99, no dependencies. System frameworks are the only exception: Cocoa,
  CoreAudio and Metal/CG on macOS; ALSA/X11 or Wayland on Linux. This is the
  same policy as ecstatica.
- Keep a 640×480 software framebuffer at 32 bpp, as in the original. The
  platform layer only scales and presents it.
- Parse file structures explicitly as little-endian, field by field. Data that
  holds 32-bit offsets or pointers goes through handles, never raw casts, so
  64-bit hosts work (arm64 macOS, x86-64 Linux, arm64 Android).
- Replace the MMX paths with plain C. Add SIMD later and only behind a flag,
  with output that matches the C path pixel for pixel.

---

## 9. Phases

Each phase ends with something runnable and checked against an oracle.

**P0 — Groundwork**
- Repo skeleton, CMake/Makefile like ecstatica, `LICENSE`, `.gitignore`.
- IDA databases for both `engine.exe` files and `gfxlib.dll`. Bootstrap the
  names (section 6). Export the dumps.
- Function records in `decomp/functions/` (seeded, see `decomp/README.md`).
  Refresh them from IDA, and confirm the ICB↔ED matches.
- Progress is tracked with `tools/progress.py` → `docs/PROGRESS.md`.

**P1 — Formats and tools (`icbtool`)**
- CLU container, the name hash function (recover it from the binary; check it
  against `filelist.txt`), `.sex` files.
- Formats: bitmaps, palettes and textures, camera and set files, actor
  meshes, animations and lights, floors, walkareas and barriers, compiled
  scripts, text.
- Done when every file in both games parses with no leftover bytes, and
  `docs/formats/` is written.

**P2 — Core runtime, headless**
- Memory and res_man, globals, objects, script VM, session load, logic tick.
- Done when ICB mission 1 runs its scripts headless and the opcode trace
  matches the original under a debugger, for N frames.

**P3 — Rendering**
- gfxlib polygon fillers, set backdrop + z-buffer, actors, text, icon menus,
  loading screens.
- Done when camera and actor snapshots match the original pixel for pixel
  (`pixel-parity`).

**P4 — Audio and video**
- Samples, speech and music through the shared mixer. Done (`docs/engine/sound.md`).
- Bink 1 decoder for the movies. Done (`docs/formats/bink.md`).

**P5 — ICB playable on macOS**
- Input, player control, routing, interaction, combat, partner AI, Remora,
  saves, options. A full playthrough.

**P6 — El Dorado**
- The ED `game_t`, then the backlog from the cross-match.
- Done when ED is fully playable.

**P7 — Platforms**
- Linux / Steam Deck (controller mapping), Windows, Android (touch controls
  from ecstatica).

---

## 10. Risks and open questions

1. **Clean-room discipline.** We will look at ScummVM, so keep a habit of
   citing the binary address for every implemented function (a
   `/* 0x4xxxxx */` comment). That shows where the code came from.
2. **ED script bytecode**: the VM is probably the same, but this has to be
   checked in P2 (argument conventions, global var layout).
3. **Bink** was expected to be the largest piece of code that no game binary
   contains. The games ship its decoder as a DLL, which was read instead.
4. **Data-embedded offsets and packing** on 64-bit hosts. Design this in P1,
   not as a retrofit.
5. Other versions: the PSX releases and other languages are out of scope
   until P7.
