# El Dorado's dice game

Code: `src/game/dice.c`, and `draw_dice` in `src/game/hud.c`. The
original's is a global (ED 0x4cabb8) without a name of its own; the
functions' names are ours.

In Spain, Tulio plays Zaragoza for pesetas. The script call
`fn_dice_game` (ED op 339, our name) runs the game to its end.

## The rules

Each has 5 pesetas. They take turns, and Zaragoza begins. In a turn:

1. The dice are thrown. (After Zaragoza's turn the throw is Tulio's.)
2. The one whose turn it is says whether the next total will be higher or
   lower, and bets 1 to 4 pesetas. The other matches the bet.
3. The dice are thrown again. The guess wins the pot; the same total wins
   too.

Zaragoza guesses at random, but higher after a 2 and lower after a 12. He
does not bet all that Tulio has, unless it is the last peseta. Tulio
cannot bet his last peseta while he has more than one.

When Zaragoza cannot match a bet with something left over, he is broke:
that throw is the last round, and if he loses it the game is over. Tulio
cannot lose the game:

- With one peseta left, the throw on which it depends is thrown again
  until it suits him (+228).
- The first throw of such a turn is from 3 to 11, so that no guess is safe.

## A cycle

`+160` is the step of Zaragoza's turn and `+164` that of Tulio's. Steps 2
and 6 of Tulio's wait for the player: left and right choose, interact
takes. A step only runs when nobody speaks, the dice lie still and the
wait after them is over (+224: 40 cycles after a throw, 20 after a bet).

The scripts do the talking. The engine puts the number of a line in the
variable `dice_speech` of `zaragoza`, and waits until the script has set
it to 0. At the end the engine sets it to -1. It also sets `talking` while
it is Zaragoza's turn, and `dice_speech` of `tulio` to 1 for a throw.

| Number | Line |
|---|---|
| 1 to 11 | the total, 2 to 12 |
| 12, 13, 14 | Zaragoza: I say, higher, lower |
| 15 or 16, 17 or 18 | he wins, he loses |
| 19, 20 to 23 | he bets, 1 to 4 pesetas |
| 24, 25 | he won or lost a bet of 4 |
| 26, 27 | the turn goes to Tulio, to Zaragoza |
| 28 | the same total |
| 29, 30 | he is broke, for the first time, again |
| 31, 32 | Tulio: higher, lower |
| 33, 34 to 37 | Tulio bets, 1 to 4 pesetas |
| 38 or 39, 40 or 41 | Tulio wins, loses |
| 42 or 43 | he may not bet it all |
| 44 or 45, 46 or 47 | a remark before a loss, and after |
| 48 | the end |
| 49, 50 | the first round's explanations |
| 51, 52, 53 | Zaragoza matches, Tulio matches, a throw |

## The screen

A row of icons slides up from below: what Tulio can choose on the left,
then the dice, the pot and Tulio's pesetas. What is not chosen is at half
brightness. A die shows 8 faces, each for a cycle longer than the last.

Sounds, all made by Zaragoza as `dice`: `spain\dice_rattle` for each face
a die shows, `spain\coins1` when his money moves and `spain\coins2` when
Tulio's does.
