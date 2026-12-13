/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * lift.h
 *
 * Lifts (In Cold Blood only). A lift is an object whose script asks
 * every cycle whether the player, or a character on a list, stands at
 * it and wants to ride. The lift's position is a feature point
 * (pxwgfeatures); a lift may also register the rectangle of its
 * platform. See docs/engine/lift.md.
 */
#ifndef ICB_GAME_LIFT_H
#define ICB_GAME_LIFT_H

#include <stdint.h>

#define LIFT_MAX 10

/* Session +24684, 24 bytes each; the count is at +24924. */
typedef struct {
    int32_t id;                 /* the lift object */
    float   x1, unknown_8, z1;  /* +4, +12 (+8 is never written) */
    float   x2, z2;             /* +16, +20 */
} LiftPlatform;

typedef struct {
    LiftPlatform platform[LIFT_MAX];
    uint8_t      count;
    /* "Lift %s says please register" and "... no items", once per run
     * (ICB 0x4e0118, 0x4e011c). */
    uint8_t      warned_register, warned_list;
} Lifts;

struct Session;

/* ICB 0x4300d0: op 366, fn_register_platform_coords (our name). */
void lift_register(struct Session *s, int32_t x1, int32_t z1, int32_t x2, int32_t z2);
/* ICB 0x42f730: fn_lift_process_list(feature, radius, up). Is the player
 * at the lift and pressing interact? Posts "lift_ascend" or
 * "lift_descend" to the player then. */
int  lift_player(struct Session *s, const char *feature, int32_t radius, int32_t up);
/* ICB 0x42f570: op 96. The first character of the lift's list within
 * radius gets "lift_ascend" or "lift_descend". */
int  lift_list(struct Session *s, const char *feature, int32_t radius, int32_t up);
/* ICB 0x42fb10: op 173. Who of the lift's list stands on it: the
 * player only when pressing interact. Sets the found slot (+76) to the
 * one, or 999. Returns a SCRIPT_FN_* code; *result is set only when
 * found. */
int  lift_list_on(struct Session *s, const char *feature, int32_t radius, int32_t radius_unused, int32_t too_near,
                  int32_t *result);

#endif
