/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * custom.h
 *
 * Built-in logic for simple animators and doors (logic modes 5..7).
 */
#ifndef ICB_GAME_CUSTOM_H
#define ICB_GAME_CUSTOM_H

#include "session.h"

/* One cycle of the current object's built-in logic. */
void custom_logic(Session *s);
/* fn_near_list's test for the current object. */
int custom_near_list(Session *s, int32_t distance);

#endif
