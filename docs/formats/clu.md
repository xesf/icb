# CLU clusters and name hashes

Both games store their data in CLU clusters. The format is the same in In
Cold Blood and El Dorado. Code: `src/core/clu.c`, `src/core/hash.c`.
Check every cluster of a game with `icbtool check <game dir>`.

## Name hash

Files and folders are found by the hash of their name:

```
h = 0
for each byte c of the name:  h = h * 131 + (signed char)c     (32-bit, wraps)
```

(ICB `0x4802d0`, ED `0x479c90`.)

The hash becomes a 7-character name of 5-bit digits from
`ABCDEFGHIJKLMNOPQRSTUVWXYZ012345`: six digits for bits 31..2, most
significant first, then one digit for bits 1..0 (ICB `0x4803a0`, ED
`0x479d60`). The released files use these names in lower case. Examples:

| Name | Hash | On disk |
|---|---|---|
| `m01_investigate_mine` | `2bfb869c` | `m/fp3ynha/` |
| `mineworkings` (a session) | `f1b4559d` | `m/fp3ynha/4g0flhb/`, `4g0flhb.sex` |

## Cluster file

All values are little-endian.

| Offset | Size | Field |
|---|---|---|
| 0x00 | 4 | Magic `CLU\0`. |
| 0x04 | 4 | Schema, always 2. The engine refuses anything else. |
| 0x08 | 4 | Header size: this table, the file table and the name texts. The first file starts here. |
| 0x0C | 4 | Number of files. |
| 0x10 | 4 | Cluster hash. The engine compares it with the cluster hash the caller asks for. How it is made from a name is not known yet. |
| 0x14 | 4 | Always `-1` so far. |
| 0x18 | 60 | Cluster name, zero-padded, for example `m01_investigate_mine\mineworkings.SEX` or `globals`. |
| 0x54 | 16 × n | File table. |

File table entry:

| Offset | Size | Field |
|---|---|---|
| 0x0 | 4 | Offset of the file name text, from the start of the cluster. |
| 0x4 | 4 | File size. |
| 0x8 | 4 | File offset, from the start of the cluster. |
| 0xC | 4 | Hash of the file name. The engine finds files by this value only. |

The name texts follow the table, zero-terminated. Each name hashes to its
entry's hash (checked on all 769 clusters of both games).

The engine reads the first 16 bytes, then the whole header
(`res_man::OpenFile`, ICB `0x466810`, ED `0x45fe60`). It walks the table for
the hash (`res_man::GetFileHeader`, ICB `0x4669c0`, ED `0x460040`).

## Where clusters are

| Path | Contents |
|---|---|
| `g/g` | Global cluster: text, fonts, global script (`globals`). |
| `g/music.clu`, `g/samples.clu`, `g/speech.clu` | Audio. |
| `m/<mission>/<session>.sex` | Session cluster. |
| `m/<mission>/<session>/*.cam` | One cluster per camera. |
| `c/<character>/*.oft` | Character clusters. |
| `a/2dart` | 2D art. |
