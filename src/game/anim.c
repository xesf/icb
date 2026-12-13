/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * anim.c
 *
 * The generic animation names, in type order (ICB 0x4ab938: 70 entries
 * of a 64-byte name and the type).
 */
#include "anim.h"

#include <string.h>

static const char *const names[ANIM_TYPES] = {
    "walk",
    "walk_to_stand",
    "walk_to_other_stand_(left_leg)",
    "walk_to_pull_out_weapon",
    "stand",
    "stand_to_walk",
    "stand_to_walk_upstairs_right",
    "stand_to_walk_downstairs_right",
    "stand_to_run",
    "stand_to_step_backward",
    "stand_crouch_to_stand",
    "stand_crouch_to_walk_crouched",
    "run",
    "run_to_stand",
    "run_to_pull_out_weapon",
    "use_card_on_slot",
    "pick_up_object_from_floor",
    "push_button",
    "being_shot",
    "being_shot_dead",
    "sidestep_left",
    "step_backward",
    "step_forward",
    "step_backward_to_stand",
    "step_backward_to_other_stand_(left_leg)",
    "stand_and_aim",
    "stand_and_shoot",
    "pull_out_weapon",
    "cord_strike",
    "low_strike",
    "hit_from_behind",
    "turn_on_the_spot_cw",
    "walk_upstairs_left",
    "walk_upstairs_right",
    "walk_downstairs_left",
    "walk_downstairs_right",
    "walk_upstairs_left_to_stood_on_stairs_facing_up",
    "walk_upstairs_right_to_stood_on_stairs_facing_up",
    "walk_downstairs_left_to_stood_on_stairs_facing_down",
    "walk_downstairs_right_to_stood_on_stairs_facing_down",
    "walk_upstairs_left_to_walk_downstairs_right",
    "walk_upstairs_right_to_walk_downstairs_left",
    "walk_downstairs_left_to_walk_upstairs_right",
    "walk_downstairs_right_to_walk_upstairs_left",
    "run_up_stairs_left",
    "run_up_stairs_right",
    "run_down_stairs_left",
    "run_down_stairs_right",
    "climb_up_ladder_left",
    "climb_up_ladder_right",
    "climb_down_ladder_left",
    "climb_down_ladder_right",
    "climb_up_ladder_right_to_stand",
    "climb_down_ladder_right_to_stand",
    "cord_stand_to_climb_up_ladder",
    "stand_to_climb_up_ladder_right",
    "stand_to_climb_down_ladder_right",
    "climb_down_ladder_left_to_slide_down_ladder",
    "slide_down_ladder",
    "slide_down_ladder_to_stand",
    "load_gun",
    "load_gun_2",
    "load_gun2",
    "cowering",
    "cowering_to_stand",
    "run_hand_through_hair",
    "shrug",
    "look_at_watch",
    "stretch",
    "scratching_backside",
};

int anim_type(const char *name)
{
    int i;

    for (i = 0; i < ANIM_TYPES; i++)
        if (strcmp(name, names[i]) == 0)
            return i;
    return ANIM_NONE;   /* "fetch generic anim [%s] not found" */
}

const char *anim_name(int type)
{
    return type >= 0 && type < ANIM_TYPES ? names[type] : "";
}
