/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * options.c
 *
 * See options.h. We read the .ini the game was installed with, but write
 * our own next to the saved games, so the game's files stay as they are.
 */
#include "options.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../core/files.h"
#include "../core/hash.h"
#include "save.h"
#include "sound.h"

/* The names of the controls in the file, in the order of PCTRL_*. */
static const char *const control_name[OPTION_CONTROLS] = {
    "Up", "Down", "Left", "Right", "Sidestep", "Run", "Crouch", "Interact", "Arm", "Attack", "Inventory", "Remora",
    "Pause"
};

static const char *const icb_movies[] = {
    "m01int2",  "m01intro", "m01accel", "m01cable", "m01chasm", "m01cut",   "m01robot", "m01robt2",
    "m01robt3", "m01outro", "m02tortu", "m02intro", "m02outro", "m03tortu", "m03intro", "m03bomb",
    "m03cord",  "m03shoot", "m03c1sep", "m03outro", "m04tortu", "m04intro", "m04lift1", "m04lift2",
    "m04spec",  "m04zapp",  "m04tube",  "m04nag",   "m04outro", "m05tortu", "m05intro", "m05outro",
    "m07tortu", "m07intro", "m07sam",   "m07doors", "m07outro", "m08intro", "m08betr",  "m08tortu",
    "m08outro", "m10intro", "m10luk",   "m10exp",   "m10miss",  "m10coptr", "m10outro"
};
static const char *const ed_movies[] = {
    "intro",    "m01bull2", "m01final", "m02start", "m02canon", "m02hay",  "m02end",  "m02final", "m03start", "m03bibo",
    "m03skull", "m03final", "m04start", "m04lava2", "m04pump",  "m04jagt", "m04jagm", "m04end",   "m04final", "tttfinal"
};

int options_movie_count(int el_dorado)
{
    return el_dorado ? (int)(sizeof(ed_movies) / sizeof(ed_movies[0]))
                     : (int)(sizeof(icb_movies) / sizeof(icb_movies[0]));
}

const char *options_movie(int el_dorado, int i)
{
    if (i < 0 || i >= options_movie_count(el_dorado))
        return NULL;
    return el_dorado ? ed_movies[i] : icb_movies[i];
}

void options_saw_movie(Options *o, int el_dorado, const char *name)
{
    int i;

    for (i = 0; i < options_movie_count(el_dorado); i++)
        if (strcmp(options_movie(el_dorado, i), name) == 0 && !o->seen[i])
            o->seen[i] = o->changed = 1;
}

void options_complete(Options *o)
{
    o->completed = o->changed = 1;
    memset(o->seen, 1, sizeof(o->seen));   /* 0x452d90 */
}

void options_default_keys(Options *o)
{
    static const uint8_t key[OPTION_CONTROLS] = { 200, 208, 203, 205, 42, 44, 45, 29, 56, 57, 28, 211, 1 };

    memcpy(o->key, key, sizeof(key));
}

/* The buttons are those the original gives a "Gravis Xterminator". */
void options_default_pad(Options *o)
{
    static const uint8_t pad[OPTION_CONTROLS] = { AXIS_UP, AXIS_DOWN, AXIS_LEFT, AXIS_RIGHT, 6, 3, 4, 1, 7, 0, 2, 5, 9 };

    options_default_keys(o);
    memcpy(o->pad, pad, sizeof(pad));
}

int options_handheld;

void options_handheld_pad(Options *o)
{
    /* A interact, B run, X attack, Y inventory, the shoulders crouch and
     * Remora, the triggers sidestep and arm. */
    static const uint8_t pad[OPTION_CONTROLS] = { AXIS_UP, AXIS_DOWN, AXIS_LEFT, AXIS_RIGHT, 6, 1, 4, 0, 7, 2, 3, 5, 9 };

    o->joystick = o->screen_relative = 1;
    memcpy(o->pad, pad, sizeof(pad));
}

void options_defaults(Options *o)
{
    memset(o, 0, sizeof(*o));
    o->subtitles = 1;
    o->see_through = 1;
    options_default_keys(o);
    memset(o->pad, PAD_NONE, sizeof(o->pad));   /* 0x416230 */
}

/* --- names ------------------------------------------------------------ */

static const struct { uint8_t key; const char *name; } key_name[] = {
    { 1, "Escape" }, { 2, "1" }, { 3, "2" }, { 4, "3" }, { 5, "4" }, { 6, "5" }, { 7, "6" }, { 8, "7" }, { 9, "8" },
    { 10, "9" }, { 11, "0" }, { 12, "Minus" }, { 13, "Equals" }, { 14, "Backspace" }, { 15, "Tab" }, { 16, "Q" },
    { 17, "W" }, { 18, "E" }, { 19, "R" }, { 20, "T" }, { 21, "Y" }, { 22, "U" }, { 23, "I" }, { 24, "O" },
    { 25, "P" }, { 26, "Left Bracket" }, { 27, "Right Bracket" }, { 28, "Return" }, { 29, "Left Control" },
    { 30, "A" }, { 31, "S" }, { 32, "D" }, { 33, "F" }, { 34, "G" }, { 35, "H" }, { 36, "J" }, { 37, "K" },
    { 38, "L" }, { 39, "Semicolon" }, { 40, "Apostrophe" }, { 41, "Grave" }, { 42, "Left Shift" }, { 43, "Hash" },
    { 44, "Z" }, { 45, "X" }, { 46, "C" }, { 47, "V" }, { 48, "B" }, { 49, "N" }, { 50, "M" }, { 51, "Comma" },
    { 52, "Full Stop" }, { 53, "Slash" }, { 54, "Right Shift" }, { 55, "Num Multiply" }, { 56, "Left Alt" },
    { 57, "Spacebar" }, { 58, "Caps Lock" }, { 59, "F1" }, { 60, "F2" }, { 61, "F3" }, { 62, "F4" }, { 63, "F5" },
    { 64, "F6" }, { 65, "F7" }, { 66, "F8" }, { 67, "F9" }, { 68, "F10" }, { 71, "Num 7" }, { 72, "Num 8" },
    { 73, "Num 9" }, { 74, "Num Subtract" }, { 75, "Num 4" }, { 76, "Num 5" }, { 77, "Num 6" }, { 78, "Num Add" },
    { 79, "Num 1" }, { 80, "Num 2" }, { 81, "Num 3" }, { 82, "Num 0" }, { 83, "Num Decimal" }, { 87, "F11" },
    { 88, "F12" }, { 156, "Enter" }, { 157, "Right Control" }, { 181, "Num Divide" }, { 184, "Right Alt" },
    { 199, "Home" }, { 200, "Up Arrow" }, { 201, "Page Up" }, { 203, "Left Arrow" }, { 205, "Right Arrow" },
    { 207, "End" }, { 208, "Down Arrow" }, { 209, "Page Down" }, { 210, "Insert" }, { 211, "Delete" }
};

const char *options_key_name(int key)
{
    size_t i;

    for (i = 0; i < sizeof(key_name) / sizeof(key_name[0]); i++)
        if (key_name[i].key == key)
            return key_name[i].name;
    return NULL;
}

/* The original asks DirectInput for these; ours are in the order main.c
 * reads them. */
const char *options_button_name(int button)
{
    static const char *const name[PAD_BUTTONS] = { "A",  "B",  "X",      "Y",     "LB",         "RB",
                                                   "LT", "RT", "Select", "Start", "Left Stick", "Right Stick" };

    return button >= 0 && button < PAD_BUTTONS ? name[button] : NULL;
}

const char *options_axis_name(int axis)
{
    static const char *const name[AXES] = { "Stick Right", "Stick Left", "Stick Down", "Stick Up" };

    return axis >= 0 && axis < AXES ? name[axis] : NULL;
}

/* --- the file --------------------------------------------------------- */

static int number(const char *v, int low, int high)
{
    long n = strtol(v, NULL, 10);

    return n < low ? low : n > high ? high : (int)n;
}

static void set(Options *o, Sound *snd, const char *section, const char *key, const char *v)
{
    int i, keys = strcmp(section, "Keyboard Mappings") == 0;

    if (strcmp(section, "Option Settings") == 0) {
        if (strcmp(key, "MusicVolume") == 0)
            snd->music_volume = number(v, 0, 128);
        else if (strcmp(key, "SpeechVolume") == 0)
            snd->speech_volume = number(v, 0, 128);
        else if (strcmp(key, "SfxVolume") == 0)
            snd->effects_volume = number(v, 0, 128);
    } else if (strcmp(section, "Video Settings") == 0) {
        if (strcmp(key, "Subtitles") == 0)
            o->subtitles = number(v, 0, 1) != 0;
        else if (strcmp(key, "Semitransparency") == 0)
            o->see_through = number(v, 0, 1) != 0;
    } else if (strcmp(section, "Controller Settings") == 0) {
        if (strcmp(key, "Device") == 0)
            o->joystick = number(v, 0, 1) != 0;
        else if (strcmp(key, "Method") == 0)
            o->screen_relative = number(v, 0, 2) == 1;
        else if (strcmp(key, "Chosen") == 0)
            o->way_chosen = 1;
    } else if (keys || strcmp(section, "Joystick Mappings") == 0) {
        for (i = 0; i < OPTION_CONTROLS; i++) {
            int n = number(v, 0, 255);

            if (strcmp(key, control_name[i]) != 0)
                continue;
            /* What it has no name for leaves the control as it was; a
             * control without a key is one we wrote so. */
            if (keys && (n == 0 || options_key_name(n)))
                o->key[i] = (uint8_t)n;
            else if (!keys && (n == PAD_NONE || (i < 4 ? n < AXES : n < PAD_BUTTONS)))
                o->pad[i] = (uint8_t)n;
        }
    } else if (strcmp(section, "Extras") == 0) {
        if (strtoul(key, NULL, 16) == hash_string("Game Completed") && number(v, 0, 1))
            o->completed = 1;
    } else if (strcmp(section, "Movie Library") == 0) {
        uint32_t hash = (uint32_t)strtoul(key, NULL, 16);
        int ed;

        /* No movie of one game has a name of the other's. */
        for (ed = 0; ed < 2; ed++)
            for (i = 0; i < options_movie_count(ed); i++)
                if (hash_string(options_movie(ed, i)) == hash && number(v, 0, 1))
                    o->seen[i] = 1;
    }
}

static void read_ini(Options *o, Sound *snd, const char *path)
{
    char line[256], section[64] = "";
    FILE *f = file_open(path);

    if (f == NULL)
        return;
    while (fgets(line, sizeof(line), f) != NULL) {
        char *v, *end;

        line[strcspn(line, "\r\n")] = '\0';
        if (line[0] == '[') {
            if ((end = strchr(line, ']')) != NULL)
                *end = '\0';
            snprintf(section, sizeof(section), "%.60s", line + 1);
        } else if ((v = strchr(line, '=')) != NULL) {
            *v++ = '\0';
            set(o, snd, section, line, v);
        }
    }
    fclose(f);
}

void options_read(Options *o, Sound *snd, const char *root)
{
    static const char *const ini[] = { "engine/icb.ini", "engine/eldorado.ini", "__support/app/engine/icb.ini",
                                       "saves/icb.ini", "saves/eldorado.ini" };
    char path[1024];
    size_t i;

    options_defaults(o);
    for (i = 0; root != NULL && i < sizeof(ini) / sizeof(ini[0]); i++) {
        if (options_handheld && strcmp(ini[i], "saves/icb.ini") == 0)
            options_handheld_pad(o);
        snprintf(path, sizeof(path), "%s/%s", root, ini[i]);
        o->way_chosen = 0;
        read_ini(o, snd, path);
        /* Version 0.1.0 wrote the other way without being asked. */
        if (options_handheld && !o->way_chosen)
            o->screen_relative = 1;
    }
    o->changed = 0;
}

int options_write(Options *o, const Sound *snd, const char *root, int el_dorado)
{
    char path[1024];
    FILE *f;
    int i, k;

    o->changed = 0;   /* tried once, not at every frame */
    save_folder(root);
    snprintf(path, sizeof(path), "%s/saves/%s.ini", root, el_dorado ? "eldorado" : "icb");
    if ((f = fopen(path, "w")) == NULL) {
        fprintf(stderr, "%s: cannot write the settings\n", path);
        return 0;
    }
    fprintf(f, "[Option Settings]\nMusicVolume=%d\nSpeechVolume=%d\nSfxVolume=%d\n", (int)snd->music_volume,
            (int)snd->speech_volume, (int)snd->effects_volume);
    fprintf(f, "[Video Settings]\nSubtitles=%d\nSemitransparency=%d\n", o->subtitles, o->see_through);
    fprintf(f, "[Controller Settings]\nDevice=%d\nMethod=%d\nChosen=1\n", o->joystick, o->screen_relative);
    for (k = 0; k < 2; k++) {
        fprintf(f, k ? "[Joystick Mappings]\n" : "[Keyboard Mappings]\n");
        for (i = 0; i < OPTION_CONTROLS; i++)
            if (!el_dorado || (i != PCTRL_ARM && i != PCTRL_ATTACK && i != PCTRL_REMORA))
                fprintf(f, "%s=%d\n", control_name[i], k ? o->pad[i] : o->key[i]);
    }
    if (o->completed)
        fprintf(f, "[Extras]\n%X=1\n", (unsigned)hash_string("Game Completed"));
    fprintf(f, "[Movie Library]\n");
    for (i = 0; i < options_movie_count(el_dorado); i++)
        if (o->seen[i])
            fprintf(f, "%X=1\n", (unsigned)hash_string(options_movie(el_dorado, i)));
    if (fclose(f) != 0) {
        fprintf(stderr, "%s: cannot write the settings\n", path);
        return 0;
    }
    return 1;
}
