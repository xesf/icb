/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * options.h
 *
 * The player's settings and the movies seen, which the original keeps in
 * engine\icb.ini or engine\eldorado.ini (ICB 0x454b80, 0x4551e0; ED
 * 0x455c30, 0x4561a0). See docs/formats/ini.md.
 */
#ifndef ICB_GAME_OPTIONS_H
#define ICB_GAME_OPTIONS_H

#include <stdint.h>

#include "player.h"

struct Sound;

#define OPTION_PAUSE    PCTRL_COUNT          /* one more control, only here */
#define OPTION_CONTROLS (PCTRL_COUNT + 1)
#define OPTION_MOVIES   47                   /* El Dorado has 20 */
#define PAD_NONE        0xFF
/* The halves of the axes of a joystick, as the original numbers them. */
enum { AXIS_RIGHT, AXIS_LEFT, AXIS_DOWN, AXIS_UP, AXES };
#define PAD_BUTTONS     12

typedef struct {
    uint8_t subtitles;       /* 0x922370 */
    uint8_t see_through;     /* 0x92237a: the parts of a scene that tint what is behind */
    uint8_t completed;       /* 0x92237e: the extras are open */
    uint8_t play_mission;    /* ED 0x608304: on the title screen, by a typed word; not kept */
    uint8_t joystick;        /* 0x4df7b4: the device, 0 the keyboard */
    uint8_t way_chosen;      /* ours: the file is from after 0.1.0, screen_relative is the player's */
    uint8_t screen_relative; /* player +48: the stick points where to go on the screen */
    uint8_t key[OPTION_CONTROLS];   /* scan codes; 0: none (0x935728..0x935760) */
    uint8_t pad[OPTION_CONTROLS];   /* an AXIS_ for the first four, else a button (0x4affdc..) */
    uint8_t seen[OPTION_MOVIES];    /* 0x932a68 */
    uint8_t changed;         /* since it was written */
} Options;

/* As installed: no joystick, and the keys the original comes with. */
void options_defaults(Options *o);
void options_default_keys(Options *o);     /* 0x4160a0 */
void options_default_pad(Options *o);      /* 0x416100: the keys too */
/* Ours, for devices that have a gamepad and no keyboard: the pad is on, with
 * the face buttons where a pad's player looks for them. */
void options_handheld_pad(Options *o);
/* The game's own .ini, then ours in <game>/saves. With options_handheld set,
 * options_handheld_pad comes between the two. */
extern int options_handheld;
void options_read(Options *o, struct Sound *snd, const char *root);
/* To <game>/saves/icb.ini or eldorado.ini; 0 if it could not. */
int  options_write(Options *o, const struct Sound *snd, const char *root, int el_dorado);
/* The movies of the library, in its order (0x446af0, ED 0x44ae60); NULL
 * past the last. */
const char *options_movie(int el_dorado, int i);
int  options_movie_count(int el_dorado);
/* One was shown (0x428e10). */
void options_saw_movie(Options *o, int el_dorado, const char *name);
/* 0x4428a0: the game was played to its end. */
void options_complete(Options *o);
/* What a key or button is called (0x414b80); NULL if there is no such. */
const char *options_key_name(int key);
const char *options_button_name(int button);
const char *options_axis_name(int axis);

#endif
