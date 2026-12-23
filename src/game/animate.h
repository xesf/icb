/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * animate.h
 *
 * Script functions that play a character's animations and turn it. Each
 * runs on the current object, over several cycles: it returns
 * SCRIPT_FN_REPEAT until it is done (logic +4, "looping", keeps where it
 * is: 100 while the file loads, then 1). "easy" ones move through
 * barriers; the others stop at them. See docs/engine/animation.md.
 */
#ifndef ICB_GAME_ANIMATE_H
#define ICB_GAME_ANIMATE_H

#include <stdint.h>

struct Session;

int animate_set_last_frame_generic_anim(struct Session *s, const char *name);
int animate_face_coord(struct Session *s, int32_t x, int32_t z, int32_t speed);
int animate_face_object(struct Session *s, const char *name);
int animate_play_generic_anim(struct Session *s, const char *name);
int animate_easy_play_generic_anim(struct Session *s, const char *name);
int animate_easy_play_generic_anim_with_pan(struct Session *s, const char *name);
int animate_reverse_generic_anim(struct Session *s, const char *name);
int animate_set_first_frame_generic_anim(struct Session *s, const char *name);
int animate_play_custom_anim(struct Session *s, const char *name);
int animate_easy_play_custom_anim(struct Session *s, const char *name);
int animate_easy_play_custom_anim_with_pan(struct Session *s, const char *name);
int animate_cycle_custom_anim(struct Session *s, const char *name);
int animate_reverse_custom_anim(struct Session *s, const char *name);
int animate_set_first_frame_custom_anim(struct Session *s, const char *name);
int animate_set_last_frame_custom_anim(struct Session *s, const char *name);
int animate_preload_generic_anim(struct Session *s, const char *name);
int animate_load_custom_anim(struct Session *s, const char *name);
int animate_preload_custom_anim(struct Session *s, const char *name);
int animate_face_nico(struct Session *s, const char *name, int away);
int animate_face_object_speed(struct Session *s, const char *name, int32_t speed);
int animate_face_id(struct Session *s, int32_t id);
/* The character goes to the prop it uses, faces it and plays an
 * animation on it (or a custom one). snap: ends exactly where the
 * animation should; only_go: does not play it. */
int animate_interact(struct Session *s, const char *name, int custom, int snap, int only_go);

#endif
