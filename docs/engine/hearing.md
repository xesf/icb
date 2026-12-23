# Hearing

Characters can hear sounds. A character listens for sound names
(`"gunshot"` in most scripts), and when an object makes one of them loud
enough where the character stands, the character has heard it. This is
logic, separate from playing sounds ([sound.md](sound.md)). Code:
`src/game/hearing.c`; the original's is at ICB `0x4715a0`..`0x471f20`, the
same in El Dorado at `0x46af70`..`0x46b8f0`.

## Hearers

A global (ICB `0x8bd060`, ED `0x59ca00`) holds up to 24 hearers (El Dorado 16). A
character becomes one when its script first calls
`fn_sound_new_entry(name)` or `fn_sound_set_hearing_sensitivity(n)`. Each
hearer has:

| Offset | Field |
|---:|---|
| 0 | object id |
| 4 | up to 10 hashes of the names it listens for (0: free) |
| 44 | hash of the sound it heard |
| 48 | has heard (byte) |
| 49 | threshold (byte): the least volume it hears, `126 - 14 * sensitivity`; sensitivity 5 (56) at first, 9 hears anything |
| 50 | suspended (byte) |

Hearers are forgotten when a session starts (ICB `0x469e20`).

## Sounds made

A sound is made when an object starts a sound effect (ICB `0x4708a0`):

- a door starting to open (`"open"`) or close (`"close"`), with its
  own sfx (`fn_set_sfx`) or `door_test`;
- a script's `fn_object_sfx` and `fn_sfx_from_object` (but not a sound
  with no object, or placed relative to a prop);
- footsteps (`"foot"`, `footsteps.md`);
- gunshots and ricochets.

It is made once, when the effect starts, at the object's position. The
last 24 different names are remembered with where they were made
(`+1260`, 16 bytes each: name, x, z, age); scripts can send a character
there (opcodes 306 and 313, not done). Every cycle the ages grow. A new
name takes the oldest slot.

## Volume

For each hearer other than the source (ICB `0x471b00`):

- d is the largest of |dx|, |dy| and |dz| between the hearer and the
  sound.
- The sfx record gives a near range (+48) and a far range (+52): 200 and
  1000 for most. Without one: 1000 and 15000.
- The volume is 127 within the near range, 0 beyond the far range, and in
  between `127 * (far²/16 - d²/16) / (far²/16 - near²/16)`, in 32-bit
  integers.
- It is halved when the sound is not in the hearer's area (ICB
  `0x471c70`): on the hearer's floor (with 40 to spare), on a floor
  shown by the same camera or linked to it, or on a floor linked by
  `fn_sound_link_floors` (10 pairs at most, El Dorado 11).

The hearer hears the sound (ICB `0x471f20`) if it is not suspended,
listens for the name, and the volume reaches its threshold. One exception:
the character the player is about to interact with does not hear a
gunshot.

## What hearing does

- A character that has heard something re-runs its logic context before
  its next cycle, as for an event (`logic.md`).
- `fn_sound_heard_this(name)` answers whether it heard that name, and
  forgets what it heard either way. `fn_sound_heard_something()` only
  asks.
- Waking from an off-camera hold, `fn_clear_all_events`,
  `fn_sound_suspend` and `fn_suspend_events` also forget it.

## The sfx lists

`m_sfxlist` (the mission's) and `s_sfxlist` (the session's) are linked
files, version 105, tagged `SFX `. Items are named by their path (for
example `mission08\dockside_t`), and found by the hash of that name, the
mission's list first. An item:

| Offset | Field |
|---:|---|
| 48 | near range |
| 52 | far range |

The rest is for playing it: [sound.md](sound.md).

## The text of a sound (ICB `0x4715d0`, ED `0x46afa0`)

A sound that is made (ICB `0x471840`) puts a text on the screen when the
game's texts have one of the sound's name: a gunshot has `<gunshot>`. It is
white, in the middle at 460 down, for 12 cycles and 2 more for each space
in it. One that shows is not replaced. The Subtitles option turns it off.
