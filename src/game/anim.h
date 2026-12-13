/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * anim.h
 *
 * Characters' generic animations: each has a type (0..69) that indexes
 * the character's animation set. Only the names so far; the animation
 * files come later.
 */
#ifndef ICB_GAME_ANIM_H
#define ICB_GAME_ANIM_H

#define ANIM_TYPES   70
#define ANIM_NONE    70   /* not a generic animation */
#define ANIM_STAND   4

/* ICB 0x408b40: the type of a generic animation by name, or ANIM_NONE. */
int anim_type(const char *name);
const char *anim_name(int type);

#endif
