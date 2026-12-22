/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * motion.h
 *
 * Characters playing their animations: each frame moves the character
 * by its ORG marker, turned by its pan, unless a barrier is in the way;
 * turning on the spot plays the turn animation and takes the pan change
 * from the markers. The original's _game_session frame-and-motion
 * functions. See docs/engine/animation.md.
 */
#ifndef ICB_GAME_MOTION_H
#define ICB_GAME_MOTION_H

#include <stdint.h>

struct Session;

/* Results of motion_test (ICB 0x409880, ED 0x408ba0). */
enum {
    MOTION_BLOCKED = 0,
    MOTION_OK      = 1,
    MOTION_STAIRS  = 2,   /* the player: stairs and nudge barriers */
    MOTION_BUMPED  = 4    /* met a barrier at a shallow angle: turned along it */
};

/* ICB 0x40b680, ED 0x40ab80 for the current character: the barriers near it. */
void motion_prepare_barriers(struct Session *s, uint32_t id, int player);
/* ICB 0x409880, ED 0x408ba0: may the current character move to (x, z) at height y?
 * Only the path for characters other than the walking player is done:
 * stairs, the nudge barriers and line crossing come with walking. */
int motion_test(struct Session *s, uint32_t id, float x, float y, float z, int player);
/* ICB 0x433dd0, ED 0x43cbc0: advances the animation `step` frames and moves the
 * character as its ORG marker does, if motion_test lets it. */
int motion_frame(struct Session *s, uint32_t id, uint32_t anim, int player, uint32_t step);
/* ICB 0x433ce0, ED 0x43cad0: motion_frame, tried a second time from the same frame
 * after a bump. 1 when the character moved. */
int motion_frame_retry(struct Session *s, uint32_t id, uint32_t anim, int player, uint32_t step);
/* ICB 0x434230: "Core_reverse": goes back `step` frames (from frame 0,
 * to the next-to-last) and moves as the ORG marker does, if motion_test
 * lets it. */
int motion_reverse(struct Session *s, uint32_t id, uint32_t anim, int player, uint32_t step);
/* ICB 0x434160: motion_reverse, tried again after a bump (from where the
 * first try left the frame). 1 when the character moved. */
int motion_reverse_retry(struct Session *s, uint32_t id, uint32_t anim, int player, uint32_t step);
/* ICB 0x4339c0: "Easy_frame_and_motion": advances `step` frames and
 * moves with the ORG marker, through barriers. */
void motion_easy_frame(struct Session *s, uint32_t id, uint32_t anim, uint32_t step);
/* ICB 0x433580: one frame forwards, wrapping, through barriers; the
 * character also turns as the ORG marker does. */
void motion_easy_frame_pan(struct Session *s, uint32_t id, uint32_t anim);
/* ICB 0x434e20: one frame of the animation; at its end, the next one
 * asked for (mega next_anim), or 1 when there is none. */
int motion_frame_or_next(struct Session *s, uint32_t id);
/* ICB 0x4340f0: wraps the frame of a looping animation; returns how many
 * times it went round. */
uint32_t motion_wrap_frame(struct Session *s, uint32_t id);
/* ICB 0x45a830 and 0x45ac90: the player turns on the spot by a frame of
 * anim, forwards or back. */
void motion_player_turn(struct Session *s, uint32_t id, uint32_t anim, int back);
/* ICB 0x434990, ED 0x43d8d0: aims the character at (x, z). Returns 0 when it already
 * faces it (within 0.1 of a turn), else 1 and sets up the turn. */
int motion_face(struct Session *s, uint32_t id, float x, float z);
/* ICB 0x4345d0, ED 0x43d480: one frame of turning on the spot with animation `anim`;
 * dir scales the pan change (1). */
void motion_turn(struct Session *s, uint32_t id, uint32_t anim, int32_t dir);

#endif
