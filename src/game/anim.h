/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * anim.h
 *
 * Characters' generic animations: each has a type that indexes the
 * character's animation set. After the generic ones come the custom
 * animation's two slots, then a value for "nothing queued". The two
 * games have different lists.
 */
#ifndef ICB_GAME_ANIM_H
#define ICB_GAME_ANIM_H

#define ANIM_MAX 93   /* slots in an animation set, both games */

typedef struct {
    int count;    /* generic animations: ICB 70, ED 89 */
    int custom;   /* the custom animation of the custom anim ops */
    int kept;     /* a copy of it, for playing (ICB 0x408a70) */
    int none;     /* mega next_anim: nothing queued */
    int stand;
    int turn;     /* turn_on_the_spot_cw */
} AnimSlots;

const AnimSlots *anim_slots(int ed);
/* ICB 0x408b40: the type of a generic animation by name, or the custom
 * slot when there is none. */
int anim_type(int ed, const char *name);
const char *anim_name(int ed, int type);

#endif
