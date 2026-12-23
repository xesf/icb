# Conversations

Code: `src/game/speech.c`, the opcode functions in `src/game/opcodes.c`.
Both games work the same way; addresses below are In Cold Blood's, with
El Dorado's differences at the end.

## How a conversation runs

1. **Request.** An object (often the player, a trigger or a prop) calls
   `fn_request_speech(scene)`. If a conversation is already under way,
   or the player is in the Remora, the call waits and runs again next
   cycle. Otherwise the scene script `scenes::<scene>` is looked up in
   the session's scripts, and the conversation starts empty. A player
   who asks stands (animation type 4, "stand"; 6 in El Dorado).
2. **Invite.** `fn_add_talker(name)` adds a talker (3 at most), and
   `fn_issue_speech_request` invites them all. Each talker gets the
   conversation id 0 (logic +128) and a context request, then the
   requester's script pauses for the cycle.
3. **Accept.** Each talker re-runs its `LogicContext`, where
   `fn_check_speech_invite` answers 1. It refuses when standing off the
   floor heights (on stairs, say). The context then picks a script that
   calls `fn_converse` every cycle.
4. **Confirm.** Next cycle, the requester's `fn_confirm_requests`
   checks that every talker has called `fn_converse`. If not, the
   conversation ends at once ("not fully subscribed") and the answer is
   0. If so, the requester joins as a talker, the music fades (ICB) and
   the scene starts.
5. **Scene.** Once a cycle, before the objects run (0x473640), the
   conversation loop checks that every talker called `fn_converse` since
   the last check. If someone did not, the conversation ends. Otherwise,
   the session's object `scenes` runs the scene script until it pauses.
   When the scene script finishes, the conversation ends.
6. **End** (0x474320). Every talker's conversation id goes back to
   424242 (none), and a player that was talking goes back to its
   previous state. The text leaves the screen. Each talker's next
   `fn_converse` then lowers its speech depth (logic +203) and lets its
   script go on.

The original has room for only one conversation; the code that would
choose between several always uses number 0.

## Lines

`fn_speak(who, line)` shows the line's text, from the session's `text`
file (a linked file of lines by name, such as `s-manufacturing.l-1`),
in the speaker's colour, and pauses the scene. The line lasts as long
as its recording, or 36 cycles with speech turned off (0x472560,
[sound.md](sound.md)). The conversation loop then counts down;
at 0 the text goes and the scene goes on. The player can skip the rest
of a line with interact (pressed anew) once it has played for 2 cycles.

Colours: a character's comes from `fn_speech_colour(r, g, b)`, and is
(0, 230, 230) until then. Any other object speaks in the default colour
(255, 245, 100), which ops 379 and 380 set and reset.

## Commands to the talkers

The scene can tell a talker to face an object (op 54), play a generic
animation (op 55), or play a custom animation forwards (op 222) or
backwards (op 364). There are 3 command slots; a talker keeps one slot
until its command is done. Each talker carries out its own command in
its `fn_converse`. `fn_speak_wait_for_everyone` (op 56) holds the scene
until every command is done. `fn_speak_set_custom(who, set)` (op 221)
gives a character a custom animation set; a custom animation, once
played, turns it off.

A command takes as many cycles as its turn or animation
(`animation.md`). Facing (ICB `0x4232f0`) turns the talker towards the
other character, or towards a prop's position, and makes it stand when
it faces it. A generic animation is played with barriers
(`fn_play_generic_anim`); a custom one is played through barriers,
forwards or backwards.

## Menus of choices

A scene can offer the player choices: `fn_speak_new_menu` (op 145) opens
a menu one level deeper (6 at most). `fn_speak_add_chooser_icon(icon)`
(op 135) adds a choice, and `fn_speak_add_special_chooser_icon(icon)`
(op 146) adds an icon that does not count as a choice.
`fn_speak_user_chooser` (op 134) shows the menu and waits for the
player's choice. `fn_speak_user_chose(icon)` (op 133) answers whether
that icon was chosen, and takes it off the menu.
`fn_speak_menu_choices_remain` (op 143) counts the choices left;
`fn_speak_clear_menu` (op 148) and `fn_speak_close_menu` (op 144) end a
menu. The menu is the icon menu ([icons.md](icons.md#the-icon-menu)).

## Other functions

| Function | What it does |
|---|---|
| `fn_get_speech_status` | 1 while a conversation is under way, or while the player is in the Remora. |
| `fn_end_conversation` (op 299) | Ends the conversation, if any. |
| `fn_speak_end_conversation` (op 147) | The scene ends the conversation. |
| `fn_speak_end_custom(who)` (op 365) | Back to the character's own animation set. |
| `fn_hold_player` (ICB op 253, ED op 191) | Talkers call it before `fn_converse`: the player stands still as it is: crouched (state 7), armed (8) or not (0). That state is kept. |
| `fn_release_player` (ICB op 255, ED op 193) | After `fn_converse`: the player goes back to the kept state. |
| `fn_speak_true` (op 142) | Answers 1. No script calls it. |

Names not found in the executables are ours: the scene commands and menu
functions above, except `fn_speak_play_generic_anim`, `fn_speak_set_custom`,
`fn_speak_add_special_chooser_icon` and `fn_speak_menu_choices_remain`,
whose names come from their debug messages.

## Layout (ICB session +19304, 852 bytes)

| Offset | Field |
|---:|---|
| +0 | talkers (3 object ids) |
| +12 | talker count |
| +16 | `fn_converse` calls since the loop's last check |
| +20 | 3 commands, 272 bytes each: talker +0, object to face +4, animation name +8 (256 bytes), kind +264 (0 face, 1 generic, 2 custom, 3 custom backwards), active +268 |
| +836 | the scene script's position |
| +840 | the speaker, -1 when no one |
| +844 | cycles left of the line |
| +848 | state: 0 not yet confirmed, 1 scene runs, 2 a line starts, 3 a line plays |
| +852 | conversations under way (0 or 1) |

## El Dorado

- The conversation is 856 bytes, with room for 4 talkers.
- A request does not wait for the Remora, and a player who asks does
  not stand.
- `fn_converse` has no line skipping.
- A talker with nothing to do gestures (ED `0x46cf00`, below).
- `fn_hold_player` and `fn_release_player` act only when the player
  calls them. A player whose stance is 1 is kept crouched (state 4).
- The voice-overs `vo_tulio` and `vo_miguel` speak in Tulio's and
  Miguel's colours.

### Gestures

A talker that is in the `stand` animation when the conversation is
requested gestures while it listens (mega +1270). It goes round these
steps (+1248):

1. It stands for 12 to 71 cycles (+1252).
2. It plays one of the three animations of its mood (+1256, at random):
   `<mood>_stand_to_idle1` to `3`. A missing one is picked again.
3. It stays on the last frame for 12 to 71 cycles.
4. It plays the animation backwards, then starts again at 1.

A command from the scene, a new mood (`fn_speak_set_mood`), op 324 and
the end of the conversation all wait until the talker stands. They cut
step 3 short.

After a command that takes more than one cycle, the talker no longer
gestures: each cycle, the original stores again whether it did (+1271).
Scenes start the gestures again with op 323.

| Op | Name (ours) | What it does |
|---:|---|---|
| 323 | `fn_speak_start_gestures(character)` | It gestures from now on. |
| 324 | `fn_speak_stop_gestures(character)` | Waits until it stands; then it gestures no more. |
