/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * anim.c
 *
 * The generic animation names, in type order: a table of 68-byte entries
 * (a 64-byte name and the type, equal to the index) at ICB 0x4ab938
 * (70 names, then 4 empty entries) and ED 0x4a0a18 (89, then 4 empty).
 */
#include "anim.h"

#include <string.h>

static const char *const icb_names[] = {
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

static const char *const ed_names[] = {
    "walk_left",
    "run_left",
    "walk_right",
    "walk_right_to_stand",
    "walk_left_to_stand",
    "walk_to_pull_out_weapon",
    "stand",
    "stand_to_walk_right",
    "stand_to_walk_upstairs_right",
    "stand_to_walk_downstairs_right",
    "stand_to_run_right",
    "stand_to_step_backward",
    "stand_crouch_to_stand",
    "stand_crouch_to_walk_crouched",
    "run_right",
    "run_to_stand",
    "run_to_pull_out_weapon",
    "use_card_on_slot",
    "pick_up_object_from_floor",
    "push_button",
    "being_shot",
    "being_shot_dead",
    "sidestep_right",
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
    "run_upstairs_left",
    "run_upstairs_right",
    "run_downstairs_left",
    "run_downstairs_right",
    "climb_up_ladder_left",
    "climb_up_ladder_right",
    "climb_down_ladder_left",
    "climb_down_ladder_right",
    "climb_up_ladder_right_to_stand",
    "climb_down_ladder_right_to_stand",
    "player_stand_to_climb_up_ladder",
    "stand_to_climb_up_ladder_right",
    "stand_to_climb_down_ladder_right",
    "climb_down_ladder_left_to_slide_down_ladder",
    "slide_down_ladder",
    "slide_down_ladder_to_stand",
    "load_gun",
    "load_gun_2",
    "cowering",
    "cowering_to_stand",
    "run_hand_through_hair",
    "shrug",
    "look_at_watch",
    "stretch",
    "scratching_backside",
    "neutral_stand_to_idle1",
    "neutral_stand_to_idle2",
    "neutral_stand_to_idle3",
    "happy_stand_to_idle1",
    "happy_stand_to_idle2",
    "happy_stand_to_idle3",
    "sad_stand_to_idle1",
    "sad_stand_to_idle2",
    "sad_stand_to_idle3",
    "upset_stand_to_idle1",
    "upset_stand_to_idle2",
    "upset_stand_to_idle3",
    "puzzled_stand_to_idle1",
    "puzzled_stand_to_idle2",
    "puzzled_stand_to_idle3",
    "angry_stand_to_idle1",
    "angry_stand_to_idle2",
    "angry_stand_to_idle3",
};

static const AnimSlots slots[2] = {
    { 70, 70, 71, 73, 4, 31 },
    { 89, 89, 90, 92, 6, 33 },
};

const AnimSlots *anim_slots(int ed)
{
    return &slots[ed != 0];
}

/* ICB 0x408b40, ED 0x407ce0, the search part. The empty entries after
 * the names would match an empty name (as type 0); not kept. */
int anim_type(int ed, const char *name)
{
    const char *const *names = ed ? ed_names : icb_names;
    int i;

    for (i = 0; i < slots[ed != 0].count; i++)
        if (strcmp(name, names[i]) == 0)
            return i;
    return slots[ed != 0].custom;   /* "fetch generic anim [%s] not found" */
}

const char *anim_name(int ed, int type)
{
    if (type < 0 || type >= slots[ed != 0].count)
        return "";
    return ed ? ed_names[type] : icb_names[type];
}
