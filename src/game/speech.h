/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * speech.h
 *
 * Conversations (In Cold Blood's addresses). One object asks for a
 * conversation and invites the others; each of them answers and then
 * "converses" every cycle, while the session's "scenes" object runs the
 * scene script (scenes::<name>) that speaks the lines and tells the
 * talkers what to do. See docs/engine/speech.md.
 */
#ifndef ICB_GAME_SPEECH_H
#define ICB_GAME_SPEECH_H

#include <stdint.h>

/* ObjectLogic +128 when the object is in no conversation. */
#define SPEECH_NO_CONVERSATION 424242

#define SPEECH_TALKERS   4   /* room for; ICB uses 3 */
#define SPEECH_COMMANDS  3
#define SPEECH_MENUS       6

/* What a scene asks a talker to do (command kind, +264). */
#define SPEECH_FACE                0
#define SPEECH_GENERIC_ANIM        1
#define SPEECH_CUSTOM_ANIM         2
#define SPEECH_REVERSE_CUSTOM_ANIM 3

/* The conversation's state (+848). */
#define SPEECH_WAITING  0   /* requested, not yet confirmed */
#define SPEECH_SCRIPT   1   /* the scene script runs */
#define SPEECH_SPEAKING 2   /* a line started this cycle */
#define SPEECH_LINE     3   /* a line is being spoken */

typedef struct {
    int32_t id;          /* +0: the talker it is for */
    int32_t target;      /* +4: SPEECH_FACE: the object to face */
    char    anim[256];   /* +8: the animation */
    int32_t kind;        /* +264 */
    uint8_t active;      /* +268 */
} SpeechCommand;         /* 272 bytes */

/* ICB session +19304, 852 bytes (ED +19052, 856 bytes: a fourth
 * talker). The original has room for one conversation only: the
 * talkers' conversation id (ObjectLogic +128) is always 0. */
typedef struct {
    int32_t        talker[SPEECH_TALKERS];   /* +0 */
    uint32_t       count;                     /* +12 */
    /* +16: fn_converse calls since the loop last looked; every talker
     * must make one each cycle, or the conversation ends. */
    uint32_t       replies;
    SpeechCommand  command[SPEECH_COMMANDS]; /* +20 */
    const uint8_t *script;                    /* +836: where the scene resumes */
    int32_t        speaker;                   /* +840: -1 when no one */
    int32_t        timer;                     /* +844: cycles left of the line */
    int32_t        state;                     /* +848 */
} Conversation;

typedef struct {
    char     list[4];    /* 0x93c928: its icon list, "m01" and so on */
    uint8_t  shown;      /* 0x93c968: activated by the chooser */
    int32_t  choices;    /* 0x93c940: choices left (special icons excluded) */
} SpeechMenu;

typedef struct {
    Conversation c;
    uint32_t     active;       /* +20156: conversations under way, 0 or 1 */
    uint32_t     keep_text;    /* +20160: never set; 0 removes a line's text at its end */
    uint32_t     menu;         /* +20176: menu depth, 0 none */
    uint32_t     line_cycles;  /* +20180: cycles of the line, for skipping */
    char         scene[256];   /* +19045 */
    /* The text block (the original's is a global, flag +180260). */
    uint8_t      text_shown;
    const char  *text;
    uint8_t      colour[3];
    /* Its foot's middle on the screen, above the speaker; not placed for
     * a voice with no place. */
    uint8_t      text_placed;
    int32_t      text_x, text_y;
    SpeechMenu   menus[SPEECH_MENUS];
} Speech;

/* The default colour of a non-character's lines (ICB 0x4c2dc4..). */
extern uint8_t speech_default_colour[3];

struct Session;

void speech_reset(struct Session *s);
/* ICB 0x473640: once per cycle, before the objects run. */
void speech_cycle(struct Session *s);
/* ICB 0x474320. */
void speech_end(struct Session *s);

/* Opcode functions: they return SCRIPT_FN_* and set *result. */
int speech_request(struct Session *s, const char *scene, int32_t *result);   /* 0x472d30 */
int speech_add_talker(struct Session *s, const char *name);                  /* 0x472f40 */
int speech_issue_request(struct Session *s);                                 /* 0x473040 */
int speech_confirm(struct Session *s, int32_t *result);                      /* 0x473110 */
int speech_check_invite(struct Session *s, int32_t *result);                 /* 0x473240 */
int speech_converse(struct Session *s);
/* El Dorado: a character starts or stops gesturing while it listens. */
void speech_idle_start(struct Session *s, int32_t id);
int speech_idle_settle(struct Session *s, int32_t id);                                      /* 0x473310 */
int speech_status(struct Session *s, int32_t *result);                       /* 0x472c40 */
int speech_speak(struct Session *s, const char *who, const char *line);      /* 0x4737e0 */
int speech_command(struct Session *s, const char *who, int kind, const char *what);
int speech_commands_pending(struct Session *s);                              /* 0x474480 */

/* Menus of choices (ICB 0x4744b0 ...). */
void speech_menu_new(struct Session *s);
void speech_menu_close(struct Session *s);
void speech_menu_add(struct Session *s, const char *icon, int counts);
int  speech_menu_choose(struct Session *s);
int  speech_menu_chosen(struct Session *s, const char *icon);
int32_t speech_menu_choices(struct Session *s);
void speech_menu_clear(struct Session *s);

#endif
