/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * player.h
 *
 * The player character's logic: the script function the player's script
 * calls every cycle (fn_player, ICB op 12), the state machine it runs
 * ("gateway"), the object the player would interact with, the floors
 * the player has been on, and whether characters near the player hear
 * its feet. There is no input yet: the player stands. In Cold Blood only;
 * El Dorado's player is different and not reversed. See
 * docs/engine/player.md.
 */
#ifndef ICB_GAME_PLAYER_H
#define ICB_GAME_PLAYER_H

#include <stdint.h>

#define PLAYER_HISTORY   10     /* floors remembered */
#define PLAYER_CRUMBS    3      /* points on the floor the player is on */
#define PLAYER_FLOOR_MAX 48

/* Player states (+8), In Cold Blood's; our names. */
#define PLAYER_STOOD              0
#define PLAYER_WALKING            1
#define PLAYER_CREEPING           2    /* walking crouched */
#define PLAYER_RUNNING            3
#define PLAYER_CROUCHED_STRIKE    4    /* has got up to strike */
#define PLAYER_RISE               5    /* has got up */
#define PLAYER_ARMED_RISE         6
#define PLAYER_CROUCHED           7    /* still, crouching */
#define PLAYER_ARMED              8    /* still, gun out */
#define PLAYER_ARMED_CROUCHED     9
#define PLAYER_HOLSTER            10   /* has put the gun away */
#define PLAYER_HOLSTER_CROUCHED   11
/* 12 to 18 and 34 play an animation, then go to the state at +12. */
#define PLAYER_NEW_ANIM           12
#define PLAYER_ARMED_STEP         13   /* a step forward; it can shoot */
#define PLAYER_ANIM_FAST          14   /* two frames a cycle */
#define PLAYER_ANIM_EASY          15   /* through barriers */
#define PLAYER_ANIM_REVERSE       16
#define PLAYER_ANIM_STILL         18   /* without moving */
#define PLAYER_INVENTORY          19
#define PLAYER_REMORA             20
#define PLAYER_STRIKE             21   /* an unarmed blow */
#define PLAYER_STAIRS             22
#define PLAYER_STAIRS_RUN         23
#define PLAYER_STAIR_STOOD        24
#define PLAYER_STAIR_TURNED       25   /* has turned round on the stairs */
#define PLAYER_LADDER             26
#define PLAYER_LADDER_ON_TOP      27   /* has got on at the top */
#define PLAYER_LADDER_OFF_TOP     28
#define PLAYER_LADDER_OFF_FOOT    29
#define PLAYER_LADDER_SLIDE       30
#define PLAYER_LOADED             31   /* has loaded the gun */
#define PLAYER_LOADED_STOOD       32   /* has loaded it from the inventory */
#define PLAYER_LOADED_CROUCHED    33
#define PLAYER_ANIM_STILL_REVERSE 34

/* The controls, held or not (GameState.controls). */
enum {
    PCTRL_UP, PCTRL_DOWN, PCTRL_LEFT, PCTRL_RIGHT, PCTRL_SIDESTEP, PCTRL_RUN, PCTRL_CROUCH, PCTRL_INTERACT,
    PCTRL_ARM, PCTRL_ATTACK, PCTRL_INVENTORY, PCTRL_REMORA, PCTRL_COUNT
};

/* What the controls ask for: +20 and +24. */
#define PLAYER_STOP       0
#define PLAYER_BACK       1
#define PLAYER_FORWARD    2
#define PLAYER_RUN        3
#define PLAYER_TURN_LEFT  1
#define PLAYER_TURN_RIGHT 2
#define PLAYER_TURN_FAST_LEFT  3   /* standing, a joystick pushed far over */
#define PLAYER_TURN_FAST_RIGHT 4

#define PLAYER_STAIR_PLACES 40

/* What the player's look turn does (look.c, ICB 0x4cc474). */
#define PLAYER_LOOK_NONE 0
#define PLAYER_LOOK_AIM  1   /* the torso aims the gun */
#define PLAYER_LOOK_HEAD 2   /* the head follows the target */

/* Input bits (+28), from the keyboard or joystick (ICB 0x45c390). The
 * names are ours, from what the states do with them. */
#define PLAYER_BUTTON_INTERACT  0x01
#define PLAYER_BUTTON_ATTACK    0x02
#define PLAYER_BUTTON_INVENTORY 0x04
#define PLAYER_BUTTON_ARM       0x08
#define PLAYER_BUTTON_REMORA    0x10
#define PLAYER_BUTTON_CROUCH    0x20
#define PLAYER_BUTTON_SIDESTEP  0x40
#define PLAYER_BUTTON_RUN       0x80

/* One floor the player went onto (session +23688, 16 bytes each). */
typedef struct {
    int32_t floor;
    float   x, z;              /* where the player stepped onto it */
    uint8_t used;              /* +12: cleared when written */
} PlayerHistory;

/* The original's _player, at session +132768 in ICB. */
typedef struct {
    int32_t  state;            /* +8 */
    int32_t  after_anim;       /* +12: the state after PLAYER_NEW_ANIM */
    int32_t  previous;         /* +16: the state to go back to (0x457710) */
    int32_t  momentum;         /* +20: PLAYER_STOP, _BACK, _FORWARD or _RUN */
    int32_t  turn;             /* +24: 0, PLAYER_TURN_LEFT or _RIGHT; standing, with a joystick, also _FAST_* */
    uint32_t buttons;          /* +28: PLAYER_BUTTON_* held */
    int32_t  target;           /* +36: the object to interact with */
    /* +44: the stick points where to go on the screen, this cycle. +48,
     * what the player chose, is Options.screen_relative. */
    uint8_t  by_screen;
    /* Set when a held button has been acted on, cleared when released,
     * so holding a button acts once. */
    uint8_t  latch_back;       /* +590: never set */
    uint8_t  latch_forward;    /* +591: after a bump, forward must be let go first */
    uint8_t  latch_remora;     /* +592; ED +652, for the map */
    uint8_t  latch_interact;   /* +593 */
    uint8_t  latch_attack;     /* +594 */
    uint8_t  latch_inventory;  /* +595 */
    uint8_t  has_gun;          /* +596 */
    uint8_t  has_target;       /* +597: target is valid */
    uint8_t  target_low;       /* +598 */
    uint8_t  target_body;      /* +599: the target is a dead body, searched crouching */
    /* On stairs or a ladder (+603..+611). */
    uint8_t  stair;            /* +603: which (session stairs) */
    uint8_t  stair_up;         /* +604: going up */
    uint8_t  stair_step;       /* +605: steps climbed this way */
    uint8_t  stair_left;       /* +606: the left foot is next */
    uint8_t  stair_climbed;    /* +607: a step was climbed: the height changes */
    uint8_t  stair_began_up;   /* +608: got on at the foot */
    uint8_t  stair_wait;       /* ED +670: cycles hung still on a ladder */
    uint8_t  stair_shadows;    /* ED: whether it cast a shadow before the ladder */
    uint8_t  stair_place;      /* +611: which of stair_at it is at */
    struct { float x, z; uint8_t used; } stair_at[PLAYER_STAIR_PLACES];   /* +88 */
    uint8_t  sidled;           /* ICB 0x4cc470: turned away from a character last cycle */
    int32_t  look;             /* ICB 0x4cc474: PLAYER_LOOK_*, what its look turn does */
    uint8_t  step_count;       /* +612: steps taken creeping */
    /* +613: the player stands at a lift's controls (lift.c); interact
     * then works the lift, not the target. Cleared by fn_player. */
    uint8_t  at_lift;
    /* El Dorado (player +0..+80): pairs of floors between which the
     * player can use a prop (fn_link_interact_floors). */
    int32_t  floor_link[10][2];
    uint32_t floor_links;
    float    target_dist;      /* session +133384: the prop target's squared distance */

    /* Floor history (session +23688..+24324). */
    PlayerHistory history[PLAYER_HISTORY];
    int32_t  history_at;       /* +23848: the newest entry */
    int32_t  last_floor;       /* +23856 */
    float    crumb[PLAYER_CRUMBS][2];  /* +23876: x, z */
    uint32_t crumb_count;      /* +23900: up to 3 */
    int32_t  crumb_next;       /* +23904 */
    int32_t  crumb_timer;      /* +23908: cycles before the next crumb */
    float    crumb_last[3];    /* +23912: x, y, z of the last crumb */
    float    floor_exit[PLAYER_FLOOR_MAX][2]; /* +23940: where each floor was left */

    uint8_t  moved;            /* session +0: a player state ran this frame */
    uint8_t  moved_before;     /* session +1: ... last frame */
    /* Session +24932, per entry of the character list: it hears the
     * player's feet (fn_can_hear_players_feet). */
    uint8_t  feet[24];
    uint8_t  feet_cleared;     /* ICB 0x935724 */
} Player;

struct Session;

/* ED 0x45b6f0 (fn_link_interact_floors): the player can use props on
 * floor b from floor a, and the other way. */
void player_link_floors(struct Session *s, const char *a, const char *b);

/* ICB 0x45b0a0, the part not yet in session.c: a new player stands. */
/* ICB 0x4465a0: the direction of (dx, dz) as a fraction of a turn:
 * atan2(dx, dz), note the order. */
double direction_of(float dz, float dx);
void player_reset(Player *p);
/* ICB 0x456a90 (op 253), ED 0x457470 (op 191): talkers call it before
 * fn_converse. The player stands still as it is (crouched, armed or not)
 * and that state is kept for player_release. ED does it only when the
 * player is the caller. */
void player_hold(struct Session *s);
/* ICB 0x456b20 (op 255), ED 0x4574f0 (op 193). */
void player_release(struct Session *s);
/* Before a frame's logic (part of ICB 0x4433b0). */
void player_new_frame(Player *p);
/* ICB 0x456b60: fn_player. Returns a SCRIPT_FN_* code. */
int  player_logic(struct Session *s);
/* The controls held, as the player's momentum, turn and buttons: ICB
 * 0x45c390, ED 0x45b750. The states and the open menus read them. */
void player_read_controls(struct Session *s);
void player_read_controls_icb(struct Session *s);
void player_read_controls_ed(struct Session *s);
/* ICB 0x456e90 (player_icb.c): one cycle of the state machine. */
int player_gateway_icb(struct Session *s);
/* ED 0x457840 (player_ed.c). */
int player_gateway_ed(struct Session *s);
/* The player steps onto stairs or a ladder; a MOTION_ result. */
int player_take_stairs(struct Session *s, uint32_t index);
int player_take_stairs_ed(struct Session *s, uint32_t index);
/* ICB 0x421dd0: onto a floor height within 15. */
void player_snap_to_height(struct Session *s);
/* ICB 0x456900: fn_prime_player_history. */
void player_prime_history(struct Session *s);
/* ICB 0x45b930: picks the object the player would interact with. */
void player_find_target(struct Session *s);
/* ICB 0x45b260: characters near the player hear its feet. kind: 0 still
 * (standing, turning), 1 running, 2 walking, 3 not met yet; noise: how
 * loud the sounds playing are, 0..100 (ICB 0x939f08). */
void player_footsteps(struct Session *s, int kind, int32_t noise);
/* ICB 0x45b630: does the current character hear the player's feet? */
int  player_feet_heard(const struct Session *s, uint32_t id);

#endif
