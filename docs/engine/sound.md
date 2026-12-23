# Sound

Sound effects, speech and music. Code: `src/game/sound.c`, mixed by
`src/core/mixer.c`. The original's is at ICB `0x46fdf0`..`0x471590` and
`0x472140`..`0x472560` over DirectSound at `0x482870`..`0x483fa0`.
El Dorado's (`0x469810`..`0x46af60`, `0x46bb10`..`0x46bf20`,
`0x47b160`..`0x47c8c0`) is the same but where noted.

## Files

All recordings are plain PCM WAV files in three clusters of the game's
`g` folder, found by the hash of their name:

| Cluster | Name hashed |
|---|---|
| `samples.clu` | the sample name with `.wav` |
| `speech.clu` | the line's name, for example `s-intro.l-1`. The session's own `speech.clu` is looked in first; a line in neither plays `unavail` |
| `music.clu` | the piece's name. ICB scripts give the hash itself |

## Time

A frame lasts `7000 / limiter` ms (ICB `0x4560d0`). The limiter is the
"frame limiter" option, 100 at first, so a frame is 70 ms, 14.3 a second.
The rate of every recording is multiplied by the limiter too.

Effects move on by a window timer of 100 ms, not by frames. We count 70 ms
a frame and tick at each 100, so a run without a clock goes the same way
each time.

## An effect's record

An item of `m_sfxlist` or `s_sfxlist` (see [hearing.md](hearing.md)):

| Offset | Field |
|---:|---|
| 0 | volume curve: a, b, c, d |
| 16 | times the volume curve repeats over the length (byte) |
| 20 | pitch curve: a, b, c, d; 1536 is an octave |
| 36 | times the pitch curve repeats (byte) |
| 40 | length, in 1/128 s |
| 44 | range of a random change of pitch, in units of 256 |
| 48, 52 | near and far range |
| 56 | offset of the sample name (byte) |
| 58 | 1: the recording loops; 2: the effect repeats (byte) |
| 59 | times over the length that another random pitch is drawn (byte); 0: only at the start |

A curve is `a t³ + b t² + c t + d` with t from 0 to 1 (`0x46fec0`, in
integers with t from 0 to 127).

## An effect's life

Up to 128 effects can be started at a time (`0x939f10`, 84 bytes each,
`SoundEffect`). Each has a sound name, to stop it by. An effect is one of:

- **at an object**: it follows a character, and stays where a prop is.
  Only these can be heard by other characters;
- **at a point**;
- **flat**: with a volume and a pan of its own (menus, the Remora).

Once a frame, before the logic (`0x470cf0`), for each effect:

1. The volume where the player stands (or whoever the camera watches) and
   the pan. The volume is the one hearing uses, but 0 for a sound outside
   the player's area. The pan is the place across the picture, 64 at its
   edges.
2. An effect that can be heard needs one of 22 channels (24, of which the
   first two are never used). If none is free it takes that of the effect
   farthest from the player, if that is farther than itself. It then
   starts from its beginning.
3. One that can no longer be heard fades by 48 a frame and gives up its
   channel. It goes on without one, and can come back.
4. At its end (position `0x4000`) an effect repeats or is freed.
5. Pitch and volume are set from the curves.

The volume is `master * place * curve`, through the table at `0x4a5d08`
(128 times the square root), times the user's setting. It becomes
`20 * (v - 127)` hundredths of a decibel, and a pan `10 * pan`.

The master volume moves by 48 a frame to its goal. In ICB that is 48 in a
conversation, 24 under the Remora and 127 otherwise. In El Dorado it is
always 127.

The sum of the squares of all volumes is the loudness (`0x939f08`, 0 to
100). At 50 other characters no longer hear the player walk, and at 75 not
run (see [player.md](player.md)).

## Speech

A spoken line lasts `ceil(seconds * 14.58)` cycles (`0x472560`), or 36
with speech turned off. A line the player skips is heard until the next
one starts.

## Music

One piece at a time. A fade takes ten ticks of 100 ms. In El Dorado a
piece whose name ends in `_t` loops; In Cold Blood's play once.

| ICB | ED | Function |
|---:|---:|---|
| 390 | 302 | `fn_preload_music(hash)`, `fn_preload_sting(name)` |
| 391 | 303 | `fn_play_music(hash)`, `fn_play_sting(name)` |
| 392 | | `fn_stop_music()`: fades and waits for silence |
| 397 | 304 | `fn_speak_stop_music()`, `fn_stop_sting()`: fades |
| 394, 398 | | `fn_speak_allocate_music(secs, hz)`, `fn_speak_deallocate_music()`: between them, 390 to 392 wait |
| 395, 396 | | `fn_speak_preload_music(hash)`, `fn_speak_play_music(hash)` |

The names of 390 to 398 and 304 are ours.

Two oddities of In Cold Blood that we keep:

- Music started while another piece fades leaves the fade's count as it
  was, and after that no fade starts (`0x483680`). The next piece still
  replaces the one playing.
- `fn_confirm_requests` asks to be run again while music plays
  (`0x473110`). The second time there is a talker more than there were
  replies, so the conversation ends.

## Settings

`MusicVolume`, `SpeechVolume` and `SfxVolume` (0 to 128) in
the settings file ([ini.md](../formats/ini.md)). Without a file we use the
installed values: 100, 128 and 120.

## What differs

- A recording starts in the frame that asks for it. The original starts it
  at the next 100 ms tick.
- An effect that is in neither list is not played. The original goes on
  with a bad record.
- Pausing silences everything at once. The original fades effects out and
  stops the music.

To hear a session without a window: `icbtool play <session> wait:300
out.wav`.
