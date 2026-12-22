/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * remora.h
 *
 * The Remora, In Cold Blood's hand-held computer (ICB 0x8ea500): a map
 * with a motion scanner, and pages of text that the scripts of the
 * session's "remora" object write. remora.c keeps its state, a cycle at
 * a time; remora_draw.c draws it. See docs/engine/remora.md.
 */
#ifndef ICB_GAME_REMORA_H
#define ICB_GAME_REMORA_H

#include <stdint.h>

#include "../gfx/bitmap.h"

#define REMORA_RANGES     32
#define REMORA_ROWS       48   /* of text */
#define REMORA_SHOWN      12   /* rows on the screen (+292) */
#define REMORA_SLICES     4
#define REMORA_DOORS      12
#define REMORA_LEVELS     5    /* menu_level_1 to menu_level_5 */
#define REMORA_ROW_TOP    115  /* the first row's y */
#define REMORA_ROW_LEFT   125
#define REMORA_ROW_WIDTH  340

/* +0: up. */
#define REMORA_OFF     0
#define REMORA_OPENING 1
#define REMORA_UP      2
#define REMORA_CLOSING 3

/* +4: the mode. What 2 to 5 are for is up to the scripts; 2 and 4 look
 * the same. The names are ours. */
#define REMORA_MOTION_SCAN 1   /* the map around the player */
#define REMORA_INFRARED    2
#define REMORA_DATABASE    3
#define REMORA_COMMS       4
#define REMORA_LOCATOR     6   /* one map with twelve numbered doors */
#define REMORA_NO_MODE     999

#define REMORA_FONT "fonts\\pc\\futura.pcfont"

/* How a row looks (its byte +4). */
#define REMORA_HEADING   1
#define REMORA_WARNING   2
#define REMORA_OPTION    4
#define REMORA_PARAGRAPH 8
#define REMORA_PICTURE   64    /* room for the picture; tab: which row of it */

typedef struct {
    int32_t x;                 /* +0: 5, from the left; 0, centred. A picture: how far right */
    uint8_t style;             /* +4 */
    uint8_t tab;               /* +5: 20 pixels each */
    char    text[62];          /* +6 */
} RemoraRow;

typedef struct {
    uint32_t up;               /* +0 */
    int32_t  mode;             /* +4 */
    int32_t  prev_mode;        /* +8 */
    int32_t  start_mode;       /* +12: the mode its script starts in; 999 none */
    RemoraRow row[REMORA_ROWS];   /* +304 */
    int32_t  scrolling;        /* +308: 0, 1 down, 2 up */
    char     speech[256];      /* +312: the line spoken (a pointer in the original) */
    uint32_t speech_cycles;    /* +316 */
    char     picture[64];      /* +320 */
    uint32_t sweep;            /* +728: the scanner's hand, degrees */
    uint32_t phase;            /* +732: of the pulse or the signal */
    float    pan;              /* +736: the map's */
    int32_t  x, y, z;          /* +740: the middle of the map, the player */
    int32_t  zoom;             /* +752: 200 */
    int32_t  zoom_min;         /* +756 (0x8ea7f4): 100 */
    int32_t  zoom_max;         /* +760 (0x8ea7f8): 512 */
    int32_t  slice[REMORA_SLICES];   /* +780: the height slices shown */
    int32_t  top, bottom;      /* +796, +800: of those */
    uint8_t  range[REMORA_RANGES][2]; /* +820: floor slices shown together */
    int32_t  progress;         /* +832: a bar; -1 none */
    int32_t  progress_end;     /* +836 */
    int32_t  scroll;           /* +840: 1/256 pixels */
    int32_t  door[REMORA_DOORS];     /* +844: the locator's doors; -1 not here */
    uint8_t  mode_changed;     /* +1024: the old mode is drawn once more */
    uint8_t  rows;             /* +1025 */
    uint8_t  first;            /* +1026: the first row shown */
    uint8_t  too_long;         /* +1027: it can scroll */
    uint8_t  has_heading;      /* +1028 */
    uint8_t  noise;            /* +1029: cycles of static left */
    uint8_t  ranges;           /* +1030 */
    uint8_t  slices;           /* +1031 */
    uint8_t  moving;           /* +1032: the text scrolls */
    uint8_t  row_height;       /* +1034: the font's */
    uint8_t  blink_count;      /* +1036 */
    uint8_t  blink;            /* +1037: 8 cycles on, 8 off */
    uint8_t  has_picture;      /* +1038 */
    int32_t  step;             /* 0x4df7f8: of the calls that wait for an icon and a line */
    /* What is drawn this cycle; the original moves these as it draws. */
    uint8_t  shown;
    int32_t  shown_mode;
    uint32_t shown_phase;
    uint8_t  shown_noise;
    uint32_t noise_seed;
    uint8_t  mine_lit;         /* 0x939968, 0x939954: mines take turns to be bright */
} Remora;

struct Session;
struct Hud;

/* ICB 0x45e9f0: at the start of a session. */
void remora_reset(Remora *r);
/* ICB 0x4602c0: brings it up, around the player. */
void remora_open(struct Session *s, int32_t mode);
/* ICB 0x45eab0: puts it away: always, or, for the player's button, only
 * while it offers icons. */
void remora_close(struct Session *s, int force);
/* ICB 0x45ecb0: _remora::CycleRemoraLogic, one cycle with the player's
 * controls. */
void remora_cycle(struct Session *s, int32_t momentum, int32_t turn, uint32_t buttons);
/* After a cycle's logic: what the original moves as it draws. */
void remora_move(struct Session *s);

/* ICB 0x45fa60: an empty page. */
void remora_clear(Remora *r);
/* ICB 0x45eb00: a new mode, while the Remora is up. */
void remora_set_mode(Remora *r, int32_t mode);
/* ICB 0x45eb30: the mode it was brought up for, or the scanner. */
void remora_start_mode(Remora *r);
/* ICB 0x45f150: _remora::SetText. A main heading (REMORA_HEADING, x 0)
 * starts a page; style 0 is an empty row. */
void remora_add_text(struct Session *s, const char *text, int style, int tab, int x);
/* ICB 0x45f3a0: a picture among the text, one a page. */
void remora_add_picture(struct Session *s, int32_t x, const char *name);
/* ICB 0x45eb60: _remora::DisplayCharacterSpeech: a line, by its hash. */
void remora_speak(struct Session *s, uint32_t line);
/* ICB 0x45ec90: noise on the screen; 0 once it is over. */
int  remora_noise(Remora *r);
/* ICB 0x45f740: a text of the session, or of the game; or NULL. */
const char *remora_text(const struct Session *s, uint32_t hash);
/* ICB 0x45fd40: the "remora" object's menu_level_1 to menu_level_5. */
void remora_get_levels(struct Session *s, int32_t level[REMORA_LEVELS]);
void remora_set_levels(struct Session *s, const int32_t level[REMORA_LEVELS]);

/* ICB 0x45ebe0: the zoom, clamped to the limits. */
void remora_set_zoom(Remora *r, int32_t zoom);
/* ICB 0x42a2b0, 0x42a300: _remora::SetMaximumZoom, SetMinimumZoom. */
void remora_set_max_zoom(Remora *r, int32_t zoom);
void remora_set_min_zoom(Remora *r, int32_t zoom);
/* ICB 0x45f590: _remora::AddFloorRange(from, to); `slices` is the line of
 * sight map's. */
void remora_add_floor_range(Remora *r, int32_t from, int32_t to, uint32_t slices);

/* How an object is marked on the map (ICB 0x45feb0). */
typedef enum {
    MARK_NONE, MARK_PLAYER, MARK_ENEMY, MARK_DEAD_ENEMY, MARK_PERSON, MARK_DEAD_PERSON, MARK_MINE_SET, MARK_MINE,
    MARK_DOOR_OPEN, MARK_DOOR_SHUT
} RemoraMark;
RemoraMark remora_mark(const struct Session *s, uint32_t id);
/* Where it is; 0 if it is shut down. */
int remora_position(const struct Session *s, uint32_t id, float at[3]);
/* Beats of the pulse, 1 to 3, by the player's hits (part of 0x4621e0). */
uint32_t remora_beats(const struct Session *s);

/* remora_draw.c: the picture for remora_add_picture. */
int remora_open_picture(const struct Hud *h, const char *name, Bitmap *b);
/* ICB 0x4606c0: _remora::DrawRemora: the whole screen.
 * Draws nothing if it is not up. */
void remora_draw(const struct Hud *h, const struct Session *s, uint32_t *screen);

#endif
