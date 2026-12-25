/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * session.h
 *
 * A game session: one location of a mission, with its objects and their
 * scripts (the engine's _game_session). This part covers how objects are
 * set up and how their scripts run each game cycle. Characters, the
 * camera, routing, sound and drawing are in files of their own.
 */
#ifndef ICB_GAME_SESSION_H
#define ICB_GAME_SESSION_H

#include <stdint.h>
#include <stdio.h>

#include "../core/linked.h"
#include "events.h"
#include "world.h"
#include "barriers.h"
#include "sight.h"
#include "camera.h"
#include "hearing.h"
#include "player.h"
#include "lift.h"
#include "speech.h"
#include "anim.h"
#include "vox.h"
#include "stage.h"
#include "route.h"
#include "stairs.h"
#include "icons.h"
#include "iconmenu.h"
#include "hud.h"
#include "chi.h"
#include "remora.h"
#include "dice.h"
#include "fade.h"
#include "sound.h"
#include "options.h"
#include "micro.h"
#include "../script/globals.h"
#include "../gfx/model.h"
#include "../script/object.h"
#include "../script/vm.h"

/* Object status. */
#define OBJ_STATUS_RUNNING 0
#define OBJ_STATUS_HELD    1   /* shut down: skipped by the cycle */

/* Object logic modes. */
#define LOGIC_MODE_SCRIPT 0    /* the object's scripts run */
#define LOGIC_MODE_NONE   1    /* frozen by fn_no_logic: nothing runs */
/* Characters asleep away from the player (camera.md): */
#define LOGIC_MODE_SLICE_HOLD      2   /* wakes in view or near in height */
#define LOGIC_MODE_OFF_CAMERA_HOLD 3   /* wakes in view */
#define LOGIC_MODE_HOLD_4          4   /* as 3 (fn_set_mega_wait_for_player) */
#define LOGIC_MODE_SIMPLE_ANIMATOR 5
#define LOGIC_MODE_BUTTON_DOOR     6
#define LOGIC_MODE_AUTO_DOOR       7
/* 2..4: a character far from the player (in height) waits; 5..7: built-in
 * logic for simple animators, button-operated doors and automatic doors.
 * Not yet reversed. */

/* El Dorado's map screen (Session.map). */
#define MAP_OFF     0
#define MAP_OPENING 1
#define MAP_UP      2

#define MEGA_MAX 24
#define AUTO_INTERACT_MAX 20

/* A character (the original _mega, 1400 bytes in ICB, 1348 in ED; only
 * the fields used so far). */
typedef struct {
    char     character[32];    /* +836: voxel image path, e.g. "generic_guard_1" */
    char     outfit[16];       /* +868 */
    float    x, y, z;          /* +900, +904, +908: position */
    uint32_t interact_target;  /* +812: object it is using */
    uint32_t weapon;           /* +828: 0 unarmed, 1 gun, 2 crouched, 3 crouched_gun;
                                * El Dorado: 0 unarmed, 1 crouched */
    uint32_t motion;           /* +832: 0 when standing (ICB 0x435040) */
    uint8_t  evil;             /* +1333: fn_set_evil; the armed player targets it first */
    char     custom[16];       /* +884: animation set of fn_speak_set_custom */
    uint8_t  use_custom;       /* +1331: plays the custom set */
    uint8_t  stood_still;      /* +1392, ED +1332: cycles seen waiting, until it does its idle script */
    int32_t  next_anim;        /* +792: the animation type asked for */
    uint8_t  speech_colour[3]; /* +1340: of its lines; (0, 230, 230) at start */
    uint8_t  dead;             /* +1385: fn_set_to_dead; no animation then */
    uint8_t  visible;          /* +1359: 1 at start; hidden ones are never in view */
    uint8_t  on_camera_floor;  /* +1339: on a floor of the player's view */
    int32_t  slice_hold;       /* +1388: fn_set_mega_slice_hold's height */
    uint8_t  in_shadow;        /* +1336: set by the stage from the light
                                * on the character (stage.c) */
    uint8_t  shade_percentage; /* +1335: fn_set_shade_percentage; in shadow
                                * below this much of 12288 brightness */
    uint8_t  shadows;          /* +1346: fn_shadows_on/off; 1 at start */
    uint8_t  shot;             /* +1345: a shot was fired; at the next
                                * frame with a hand marker the stage
                                * throws out a case and flashes the gun
                                * (ICB 0x475ed0) */
    Smoke    smoke;            /* +1124: puffs from its mouth (stage.c) */
    /* The spent case (ICB 0x40c880, 0x40c8d0), in its space. */
    uint8_t  case_flying;      /* +1326 */
    int16_t  case_pos[3];      /* +1310 */
    int16_t  case_vx, case_vy; /* +1318, +1320: 4 and 16 at first */
    int16_t  case_floor;       /* +1322: bounces below -this; 0 */
    uint8_t  case_bounces;     /* +1324 */
    uint8_t  case_bright;      /* +1325: 200 at first, 8 less a cycle */
    /* Its own lamp (+1184): a lamp of the camera's kind, of one state,
     * lighting the points around it (ICB 0x441f40, 0x442060). */
    int32_t  lamp_cycles;      /* +1300: 0 off, else the cycles left + 1 */
    uint16_t lamp_colour[3];   /* +1252: 4096 = 256 */
    uint16_t lamp_max;         /* +1258: the largest of the three */
    int16_t  lamp_offset[3];   /* +1304: from its feet, turned with it */
    uint8_t  lamp_reach_set;   /* +1187: a reach was given */
    int32_t  lamp_fade2;       /* +1292: fades out past this squared distance */
    int32_t  lamp_reach2;      /* +1296: and is gone past this one */
    int32_t  lamp_pos[3];      /* +1260: where it was last drawn */
    uint8_t  interacting;      /* +1329 (ED +1274) */
    /* +1393/+1396 (ED +1340/+1344): when set, this height is used instead
     * of y to find the floor (fn_lock_y, fn_unlock_y). */
    uint8_t  floor_y_set;
    float    floor_y;
    /* The logic's +140 in the original: its animation set, made by
     * fn_set_voxel_image_path and remade by weapon changes. */
    VoxImage vox;
    MegaBarriers route;        /* +0..+788: the barriers near it */
    uint8_t  anim_speed;       /* +1343: frames an easy animation moves per cycle; 1 at start */
    float    use_x, use_z;     /* +816, +824: where to stand to use the prop (animate_interact) */
    uint8_t  strike_override;  /* +1337: fn_set_strike_overide: the player's blow runs its "strike" */
    uint8_t  shoot_override;   /* +1338: fn_set_shoot_overide: a shot runs its "shoot" */
    /* Footsteps (footstep.c). */
    uint8_t  foot_down;        /* +1356: a foot came down on the last frame */
    uint8_t  foot_weight;      /* +1357: loudness, 0..200%; 100 at start */
    uint8_t  special_footsteps;   /* +1358: steps with the session's special sound */
    uint8_t  foot_volume;      /* ours: of the last step, 0..127 */
    char     mesh[32];         /* vox (ED +28828): the .rap to draw, "mesh.rap" at start */
    char     texture[32];      /* vox +23428 (ED +29116): the .revtex, "material.revtex" at start */
    uint8_t  no_crouch;        /* ED +1335: in the "barrel" and "dress" outfits */
    uint8_t  inventory_active; /* ED +1334: 1 at start */
    int32_t  mood;             /* ED +1124: 0 neutral, 1 happy, 2 sad, 3 upset, 4 puzzled, 5 angry */
    /* Turning on the spot (ICB 0x434990): what is left to turn (+796,
     * turns), the pan to end at (+800), which way (+1330: 1 clockwise
     * in pan terms, the pan going up) and the pan aimed at (+808). */
    float    turn_left;
    float    turn_to;
    uint8_t  turn_up;
    float    face_pan;
    /* Walking a route (route.c): the route (+928), in use (+924), the pan
     * its leg turns to (+804), the clearance it keeps from barrier ends
     * (+1384, ED +1324: 25 at start, fn_set_door_width) and walking
     * backwards (+1344, ED +1286; set by functions not reversed yet). */
    Route    path;
    int32_t  route_active;
    float    route_pan;
    uint8_t  clearance;
    uint8_t  backwards;
    /* El Dorado (+1333): the half stride playing is the right foot's;
     * routing alternates them. */
    uint8_t  right_stride;
    /* +1332: fn_set_to_exclusive_coords (op 229); read by 0x443dd0, not
     * reversed yet. */
    uint8_t  exclusive_coords;
    /* +1327: fn_push_coords (op 303) kept x, y, z at +912..+920; a
     * micro session saves those instead of where the character is. */
    uint8_t  coords_saved;
    float    saved_x, saved_y, saved_z;
    /* The bones the engine turns (look.c), at vox +1758, +1778 and +1798:
     * the head and jaw while speaking, and where it looks. look_wish
     * (+1818, ED +2034) is what a script asks the player to look at. */
    BoneTurn neck, jaw, look;
    BoneTurn brow_r, brow_l;   /* El Dorado (vox +1994, +2014) */
    int16_t  look_wish[3];
    /* El Dorado: what a talker does while it listens (speech_idle).
     * +1270 on, +1248 which step, +1252 cycles to wait, +1256 which of
     * the three animations of its mood. */
    uint8_t  idle;
    int32_t  idle_step, idle_wait, idle_pick;
    char     held_set[32];     /* ED vox +29916: holds this set's pose.rap; "": its own set's */
    int32_t  height;           /* ED +1260: fn_set_mega_height; 170 at start */
} Mega;

/* What the engine keeps per object while it runs (its _logic record; the
 * offsets are those of the original structure). */
typedef struct {
    uint32_t       status;           /* +20 */
    uint32_t       mode;             /* +24 */
    uint32_t       level;            /* +92: 0 = LogicContext, 1 = chosen script, 2 = fn_gosub's */
    /* +96, +100, +104: where each level resumes; level 2 is a script
     * run by fn_gosub, which returns to level 1 when it ends. */
    const uint8_t *pc[3];
    const uint8_t *chosen;           /* +112: script chosen for level 1 */
    int32_t        floor;            /* +28: index in pxwgfloors */
    uint32_t       image_type;       /* +120: 1 = character (mega) */
    Mega          *mega;             /* +144 */
    float          prop_x, prop_y, prop_z;   /* +148..+156: props only */
    float          prop_pan;         /* +160 */
    float          pan;              /* +164 (ED +176) */
    /* El Dorado +164: how near the player must be to use this prop,
     * squared (fn_set_interact_distance). In Cold Blood has the default,
     * 500, fixed. */
    float          interact_dist2;
    /* +80..+88: hashes of its own sfx for "gunshot", "ricochet" and
     * "tinkle" (fn_set_sfx); a door's for "open" and "close". 0: the
     * default. */
    uint32_t       sfx[3];
    uint8_t        position_set;     /* +200 (ED +458): placed from a file */
    /* +136: the frame of the animation playing: a prop's step, or a
     * character's frame of anim (+132). */
    uint32_t       anim_step;
    /* +32..+76: an area the original uses for two things at once: the
     * near list of fn_object_name_to_list (count at +32, up to 10 object
     * ids from +36, the one found at +76) and the parameters of the
     * built-in logic (modes 5..7). Read it with LOGIC_AREA. */
    int32_t        area[12];
    /* +124: the object's kind for the engine. Op 285 sets it from the
     * script (5 the player and chi, 3 guards, 2 a mine); the door
     * set-ups set 1 (button door) and 7 (auto door). 4 aims sight 40
     * higher (0x40cd20). */
    int32_t        custom_kind;
    int32_t        look_height;      /* +172 (ED +184): fn_set_look_height; -1 at start */
    int32_t        far_mode;         /* +188: 5 at start; see logic.md */
    uint8_t        off_floor_reported;  /* ours: warn once */
    uint8_t        asleep;           /* +204: skipped by the cycle until woken */
    uint8_t        on_camera;        /* +205: in the current camera's view */
    int32_t        unknown_180;      /* +180: cleared on sleep and fn_no_logic */
    uint8_t        interact;         /* +198: fn_set_interact/fn_stop_interact */
    /* +201: how the player can interact with this prop. 1: only when
     * crouching (ICB op 389); 2: from any side, facing it
     * (fn_three_sixty_interact). */
    uint8_t        interact_flags;
    /* El Dorado: with interact_flags 4 (fn_radial_interact), the player
     * uses the prop from any side within this distance (logic +172). */
    int32_t        interact_radius;
    int32_t        anim;             /* +132: the animation type playing */
    float          anim_pan;         /* +168: the pan of the ORG marker of the frame shown */
    uint8_t        context_request;  /* +199: rerun the context next cycle */
    /* +203: how deep in a conversation: raised on accepting an invite
     * or confirming one's own, lowered by fn_converse once it ends.
     * The logic does not re-run the context at 1 or 2. */
    uint8_t        speech_state;
    /* +128: the conversation it talks in, always 0; or
     * SPEECH_NO_CONVERSATION. */
    int32_t        conversation;
    /* +4: set while an opcode function that spans cycles (fn_pause, ...)
     * is in progress; +12 is its counter. +8 keeps +4 across an
     * interaction. A context switch clears +4 and +12. */
    int32_t        looping;          /* +4 */
    int32_t        saved_looping;    /* +8 */
    int32_t        loop_counter;     /* +12 */
    /* A sparkle (ops 412, 413): drawn at the object's place plus this
     * offset (+192..+196) while on (+206). Not drawn yet (render.md). */
    int16_t        sparkle_offset[3];
    uint8_t        sparkle;
    /* +202: turning while it walks (route.c); then it is drawn at +176,
     * which follows the pan a tenth of a turn a cycle. */
    uint8_t        turning;
    float          draw_pan;
} ObjectLogic;

#define LOGIC_AREA(L, off) ((L)->area[((off) - 32) / 4])

/* Game-wide state that outlives a session. */
typedef struct {
    Globals          globals;
    int              player_globals_done;   /* "player::globals" ran */
    /* Global in the original, so it lasts from one session to the next. */
    EventManager     events;
    Hearing          hearing;               /* ICB 0x8bd060 */
    Sound            sound;                 /* ICB 0x939f08, 0xa5b2d8 */
    IconLists        icons;                 /* ICB 0x8d7988 */
    IconMenu         menu;                  /* ICB 0x914540 */
    HealthBar        bar;
    uint32_t         sparkle_count;         /* ICB 0x939dc8 */
    uint8_t          remora_colours;        /* ICB 0x8ea909: which of its three sets */
    /* The Hud, for the Remora's text: its rows depend on the font. NULL
     * when running without art. */
    const struct Hud *hud;
    /* +4: the character the camera follows instead of the player, or 0
     * (fn_set_watch). +8: the mode the Remora was in, to bring it up
     * again when it is the player's turn; -1 (here 0, and the mode + 1)
     * when it was down. */
    int32_t          watch;
    int32_t          watch_remora;
    char             mail[32];              /* ICB 0x8ea87c: a mail for the Remora, or "" */
    Fade             fade;                  /* ICB 0x921d28 +72 */
    uint32_t         strips;                /* ICB 0x9354e4: cycles, for the polygons that change */
    Bars             bars;                  /* ICB 0x921d28 +48 */
    int              el_dorado;             /* 0: In Cold Blood, 1: El Dorado */
    uint8_t          controls[PCTRL_COUNT];   /* held; set by whoever runs the game */
    /* A joystick, set likewise: x to the right and y down, -127 to 127,
     * 0 near the middle (0x415eb0). Its buttons are in controls. */
    struct {
        uint8_t there;
        uint8_t on;          /* it is there, and the options say to use it */
        int32_t x, y;
        /* Ours. keys: x and y are to be taken as four keys (the directions
         * of a gamepad). hold_view: when the camera changes under way, the
         * player goes on as before until the stick is moved. */
        uint8_t keys, hold_view, held;
        int32_t held_angle, held_facing;
    } stick;
    Options          options;
    /* The mission (ICB 0x921a8c): a session to change to at the start of
     * the next frame (fn_change_session), and the door the player then
     * arrives by, which the new session's first cycle can ask about. */
    char             next_session[32];      /* +64 */
    char             arrival[32];           /* +96 */
    int32_t          player_hits;           /* +128: the player's "hits" across */
    /* What the player carries (ICB 0x45b190..0x45b200). */
    int32_t          bullets;               /* +136: in the gun */
    int32_t          clips;                 /* +140: spare clips; each fills the gun with
                                             * the global bullets_per_clip */
    int32_t          health_packs;          /* +144: at most 2 picked up */
    /* ICB 0x4df7fc: bytes of sound memory kept for music
     * (fn_speak_allocate_music); 0 when none. 0x4df800: the seconds of
     * speech that are then left. */
    int32_t          music_bytes;
    float            speech_secs;
    uint8_t          change_session;        /* +77952 */
    uint8_t          arrived;               /* +77953 */
    /* +437: the session running; its hashed file name when it was started
     * by its file and the game script does not name it (micro.h). */
    char             session_key[32];
    MicroSessions    micro;                 /* +488 */
    /* The screen's shake (ICB 0x939ddc..0x939df8, fn_shake_screen): the
     * offset the scene is drawn at now (x, and y in half pixels), the
     * one it moves to, the range and the cycles left. */
    struct {
        int32_t offset[2];   /* 0x939ddc, 0x939de0 */
        int32_t target[2];   /* 0x939de4, 0x939de8 */
        int32_t range[2];    /* 0x939dec, 0x939df0 */
        int32_t cycles;      /* 0x939df4 */
        uint8_t running;     /* 0x939df8 */
    } shake;
    /* The mission is over (+484, ED +432: fn_end_mission); what happens
     * then is up to who runs the frames (mission.h). */
    uint8_t          mission_over;
    char             mission_number[3];     /* "08", of m08_entering_island_base; "" if not known */
    char             movie[16];             /* a movie to show before the next frame, or "" */
    uint8_t          movie_fades;           /* the picture goes to black first */
    uint8_t          follow_running;        /* ED 0x6086a0: op 340's character runs */
    uint8_t          seed_from_clock;       /* for whoever wants El Dorado's random numbers to differ */
    /* The timer on the screen (ICB 0x94535c..0x945368, ops 357, 358): it
     * shows a global that a script counts down. */
    struct {
        uint8_t  on;           /* 0x945368 */
        uint32_t global;       /* 0x945360: hash of its name */
        int32_t  per_second;   /* 0x945364 */
        int32_t  low;          /* 0x94535c: red below this */
    } timer;
    /* The game over screen (mission.h). */
    struct {
        uint8_t up, black, held;
        int32_t item;
        uint8_t heard[4];      /* 0x9324a4: the lines about the player's death heard so far */
    } over;
    unsigned         debug_views;           /* ours: DEBUG_..., drawn over the scene (debug.h) */
    ScriptFn        *table;                 /* where the opcode table is built */
    const ScriptFn  *fns;                   /* opcode table of the game */
    const char *const *fn_names;
    int              fn_count;
} GameState;

typedef struct Session Session;

/* Called for every opcode function call (tracing). */
typedef void (*SessionTrace)(Session *s, int fn, int argc, const ScriptValue *params);
typedef void (*SessionTraceReturn)(Session *s, int fn, int rc, ScriptValue result, int has_result);

struct Session {
    GameState   *game;
    uint8_t     *objects_data;   /* writable copy: variables live here */
    uint8_t     *scripts_data;
    uint32_t     objects_size, scripts_size;
    Linked       objects, scripts;
    uint32_t     count;
    ObjectLogic *logic;
    ScriptObject *obj;
    ScriptVM     vm;
    /* markers, floors, features, prop anims, barrier list, routing, line
     * of sight */
    char         dir[512];        /* the session's folder: the cluster's name */
    uint8_t     *world_data[10];  /* ... walkarea, m_sfxlist, s_sfxlist */
    FloorWorld   floors;
    Markers      markers;
    Linked       features;       /* "nico": prop positions */
    Linked       prop_anims;     /* pxwgpropanims */
    Barriers     barriers;
    LosMap       los;
    Sight        sight;          /* a global in the original */
    Cameras      cameras;
    Stage        stage;        /* the characters to draw (stage.c) */
    /* El Dorado shows what the player can use by its brightness (session
     * +154872..+154880; on: 0x5f54a1, 0x5f54ad). In Cold Blood has the
     * same, never on. */
    struct {
        uint8_t  actors_on, props_on;
        int32_t  actor, prop;  /* -1 none */
        uint32_t phase;        /* 0..23 */
    } glow;
    Linked       sfx[2];         /* m_sfxlist (the mission's), s_sfxlist */
    uint8_t      first_cycle;    /* +135806: until the first cycle ends */
    RouteBuilder route_builder;  /* +12 */
    int32_t      socket_id;      /* +4: the object whose socket was called last */
    /* +135116: objects used by walking into reach (id + 1). */
    uint8_t      auto_interact[AUTO_INTERACT_MAX];
    uint8_t      ladder_top;     /* +135801: the player gets on or off at a ladder's
                                  * top; the camera stays meanwhile */
    Stairs       stairs;         /* +121928 (ED +146100) */
    /* +24324: areas that carry the player along (ICB op 268). */
    struct {
        uint8_t used;               /* +0 */
        float   x0, y, z0, x1, z1;  /* +4..+20: the area, at height y */
        float   dx, dz;             /* +24, +28: added every frame */
    } conveyor[10];
    /* Footstep sounds (ops 360, 361; footstep.c):
     * the default (+137176), on special floors (+137180), on ladders
     * (+137184), and per floor (+137188, up to 32; count +137444).
     * Hashes of sfx names. */
    uint32_t     footstep_sfx, footstep_special, footstep_ladder;
    struct { int32_t floor; uint32_t sfx; } footstep_floor[32];
    uint32_t     footstep_floor_count;
    uint8_t      route_made;     /* +19044: a route was made this cycle */
    /* Per object: the frame its prop shows (the original's array at
     * session dword 31219). */
    uint32_t    *prop_state;
    Mega         megas[MEGA_MAX];
    /* Built at the end of Initialise_objects: running characters. */
    uint8_t      mega_list[MEGA_MAX];   /* session +136616 */
    uint32_t     mega_list_count;       /* +136640 */
    int32_t      player_id;             /* -1 if none */
    uint8_t      player_live;           /* +133368 */
    Player       player;                /* +132768 */
    Lifts        lifts;                 /* +24684 */
    Speech       speech;                /* +19304 */
    /* A shot the player has taken: its torso jerks (look.c). */
    BoneTurn     recoil;                /* +133336 */
    uint8_t      hit;                   /* +133377: 3 when shot, less one each cycle */
    int8_t       hit_by;                /* +133378: the object that shot */
    int32_t      show_health;           /* +24928: cycles the health bar shows: after a pack, or a shot */
    Linked       text;                  /* +135112: the session's "text": lines by name */
    char         root[512];             /* the game folder: the session's, three up */
    VoxOutfits   outfits;               /* outfit clusters read so far */
    /* +20192..+20200: what the last motion test found (ICB 0x40a2a0): a
     * barrier met at a shallow angle (bump), the pan to slide along, and
     * the pan to be pushed along, or 3 for none. */
    float        bump_pan;
    uint8_t      bump;
    float        bump_push;
    uint8_t     *text_data;
    /* Called for each line spoken, for tracing; may be NULL. */
    void       (*speech_line)(struct Session *s, int32_t who, const char *line, const char *text);
    int32_t      chi_id;                /* +23868, set by fn_register_chi */
    Chi          chi;                   /* +23852..+23936 (chi.c) */
    /* A global (ICB 0x8ea500) that the session's constructor resets. */
    Remora       remora;
    /* El Dorado's own (globals in the original, reset by a new session):
     * the map screen (0x5a7dc8) and the dice game. */
    uint8_t      map;
    Dice         dice;
    uint8_t      chi_registered;        /* +135805 */
    uint32_t     mega_count;
    uint32_t     cur_id;
    int          initialising;   /* inside Initialise_objects */
    uint32_t     cycle;
    SessionTrace trace;
    SessionTraceReturn trace_return;
    void        *user;
};

int session_open(Session *s, GameState *game, const char *cluster_path);
void session_close(Session *s);
void session_init_objects(Session *s);
void session_cycle(Session *s);
/* One frame: a logic cycle, then the camera director; a camera change
 * runs another cycle at once, as the original does. */
void session_frame(Session *s);
void session_shut_down_object(Session *s, const char *why);
const uint8_t *session_script(const Session *s, uint32_t hash);

/* Calls on the current object, for opcode functions. */
int session_context_chosen_logic(Session *s, uint32_t script_hash);
int session_start_player_interaction(Session *s, uint32_t script_hash);
/* ICB 0x45bfe0 (part): the player uses an object: its interaction script
 * runs now, and may start one for the player. */
void session_run_interact(Session *s, uint32_t id);
/* ICB 0x45c2a0: the current character runs object id's script of this
 * name; 0 if it has none. */
int session_start_interaction(Session *s, const char *script, uint32_t id);
/* ICB 0x42d4d0: Call_socket: runs object id's script of this name now,
 * for the current object; 0 if it has none. *result: its value. */
int session_call_socket(Session *s, uint32_t id, const char *script, int32_t *result);

#endif
