# Linked data files

Most files inside a session cluster share one container: a 0x34-byte file
header, then a table of items sorted by name hash. The engine calls it
`pxLinked_data_file`. The format is the same in both games. Code:
`src/core/linked.c`. List one with `icbtool items <cluster> <file>`.

| File | Description text | Version | Type | Flags | Item names |
|---|---|---|---|---|---|
| `text` | Linked text | 1 | `LNKT` | 6 | hash only |
| `*.ttpc` (global text, in `g/g`) | | 1 | `LNKT` | 2 | hash only |
| `scripts` | Linked scripts | build number¹ | `LSCR` | 2 | hash only |
| `objects` | Linked objects | 0 | `LOBJ` | 0 | stored |
| `walkarea` | Linked walkareas | 1 | `WAL ` | 0 | stored |
| `m_sfxlist`, `s_sfxlist` | Compiled SFXs | 105 | `SFX ` | 0 | stored |
| `pxwgfloors`, `pxwgpropanims` | Prop info / animation file (linked) | 300 | 0x11 | 0 | stored |
| `pxwgbarrierlist`, `pxwgfeatures` | Linked file / Prop info file (linked) | 200 | 0x11 | 0 | stored |
| `pxwglineofsight`, `pxwgrouting` | Linked file (linked) | 200 | 0x11 | 1 | stored |

¹ ICB 963730, ED 800750. Same value in every session of a game.

`walkarea` is empty (0 bytes) in 3 ICB and all 9 ED sessions. `markers` is
not a linked file.

## File header (0x00–0x33)

| Offset | Size | Field |
|---|---|---|
| 0x00 | 4 | Version, per file type (see the table). |
| 0x04 | 4 | Type: a 4-character tag or a number. |
| 0x08 | 12 | Zero in every file seen. |
| 0x14 | 32 | Description text, zero-padded. |

## Item table

| Offset | Size | Field |
|---|---|---|
| 0x34 | 4 | Number of items. |
| 0x38 | 1 | Flags. Bit 0: the engine warns "This file is not searchable by name" when an item is fetched by name. Bit 1: names are not stored. Bit 2: set on `text` only, meaning unknown. |
| 0x39 | 3 | Zero. |
| 0x3C | 16 × n | Entries. |

Entry:

| Offset | Size | Field |
|---|---|---|
| 0x0 | 4 | Offset of the name text. When names are not stored, every entry points at the same place. |
| 0x4 | 4 | Offset of the item data, from the start of the file. |
| 0x8 | 4 | Size of the item data. |
| 0xC | 4 | Hash of the item name (`docs/formats/clu.md`). Entries are sorted by this value, unsigned. |

Items follow the table, in order, 4-byte aligned.

A lookup by name hashes the name and binary-searches the table
(ICB `0x480710`, ED `0x47a0d0`). The pointer to an item is the file start
plus its data offset (`Fetch_item_by_name`, ICB `0x47ebb0`, ED `0x4788c0`).

## Items

- `text`, `*.ttpc`: one zero-terminated string per item. The hash is of a
  line label that is not stored.
- Floors, features, barriers and the others: see their own pages (to do).
