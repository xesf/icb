/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * sound.h
 *
 * Playing sound effects, speech and music. The addresses are In Cold
 * Blood's (0x46fdf0 to 0x471590, 0x472140 to 0x472560); El Dorado's
 * code is the same but for the levels under speech and its music. See
 * docs/engine/sound.md.
 *
 * All of it runs whether or not anything is heard: the effects draw
 * random numbers, lines wait for their recording and conversations for
 * the music, so a game without a mixer goes the same way as one with.
 */
#ifndef ICB_GAME_SOUND_H
#define ICB_GAME_SOUND_H

#include <stdint.h>

#include "../core/mixer.h"

#define SOUND_MAX    128        /* effects started at a time */
#define SOUND_NOBODY 0xFFFFFF   /* no object: placed by volume and pan */
/* The frame limiter at its default, 100%: 7000 / 100 (ICB 0x4560d0). */
#define FRAME_MS     70
#define SOUND_TICK_MS 100       /* the window's timer (ICB 0x482870) */

/* An effect that was started, 84 bytes in the original (0x939f10). */
typedef struct {
    int32_t  object;      /* +0: who makes it; -1 when free */
    uint32_t name;        /* +4: hash of the sound's name, to stop it by */
    int32_t  channel;     /* +8: -1 while it is not heard */
    float    x, y, z;     /* +12; for nobody: the pan, 0, the volume */
    int32_t  start;       /* +24: the position it starts from when it comes
                           * into hearing: -1 - cycles to wait */
    int32_t  level;       /* +28: the volume set last, 0..127 */
    const uint8_t *sfx;   /* +32: its record (the original keeps the index) */
    int32_t  speed;       /* +36: added to the position each tick */
    int32_t  position;    /* +40: 0..0x4000 through its length; below 0 it
                           * waits, a cycle for each */
    uint32_t rate;        /* +44: the rate set last */
    uint32_t base_rate;   /* +48: the recording's */
    int32_t  detune;      /* +52: a random change of pitch */
    int32_t  next_detune; /* +56: the position to draw another at */
    int32_t  pan;         /* +60 */
    float    offset[3];   /* +64: from the object */
    uint8_t  follows;     /* +76: moves with the object, a character */
    uint8_t  volume;      /* +77: its own, 0..127 */
    uint8_t  ending;      /* +79: fades out, then loses its channel */
    uint8_t  finished;    /* +80: ... and is freed */
} SoundEffect;

/* Speech and music play one recording each. */
typedef struct {
    uint32_t key;         /* what is loaded: its hash, 0 for nothing */
    double   seconds;     /* its length */
    int32_t  left;        /* ms; 0 when not playing */
    uint8_t  loop;
    int32_t  volume;      /* hundredths of a decibel */
    int32_t  fade_ticks;  /* +28: ticks until a fade ends */
    int32_t  fade_step;   /* +32: taken off each tick; 0: no fade */
} SoundStream;

typedef struct Sound {
    SoundEffect effect[SOUND_MAX];
    uint32_t    channels;         /* 0x93c91c: a bit for each in use */
    int32_t     master;           /* 0x4c222c: goes to its goal by 48 a cycle */
    int32_t     loudness;         /* 0x939f08: 0..100, how loud it all is: others do
                                   * not hear the player's steps over it */
    int32_t     clock;            /* ms since the last tick */
    SoundStream music;            /* 0xa5b2d8 */
    SoundStream speech;           /* 0xa5b2dc */
    /* 0x4c2218..0x4c2220: 0..128, from the game's .ini. */
    int32_t     speech_volume, effects_volume, music_volume;
    uint8_t     ready;            /* sound_init was called */
    Mixer      *mixer;            /* where it is heard; may be NULL */
} Sound;

struct Session;

/* With the volumes as installed; options_read has the player's. */
void sound_init(Sound *snd);
/* After music_volume and the others are changed: what plays now too. */
void sound_volumes_changed(Sound *snd);
/* A menu's sound: an item chosen, or only gone to. */
void sound_menu(Sound *snd, const char *root, int chose);

/* Object `id` starts an effect (by hash, or by name if that is 0) under
 * the name `name`. The offset is from the object, but for a prop the
 * original leaves it out. Characters may hear it (hearing.c). */
void sound_from_object(struct Session *s, int32_t id, uint32_t hash, const char *sfx, const char *name,
                       const float offset[3], int32_t wait, int32_t volume);
/* The same at a place, which nobody hears. */
void sound_at_point(struct Session *s, int32_t id, const char *sfx, const char *name, const float at[3],
                    int32_t wait);
/* Without a place. pan: -127..127. */
void sound_flat(struct Session *s, const char *sfx, const char *name, int32_t volume, int32_t pan);
/* Ends the object's effects of this name, and those of nobody. */
void sound_stop(struct Session *s, int32_t id, const char *name);
/* All effects at once, when a session ends. */
void sound_stop_all(Sound *snd);

/* Once a frame, before the logic. */
void sound_cycle(struct Session *s);
/* Time passes: the effects and the fades move on. */
void sound_advance(Sound *snd, int32_t ms);

/* Speaks a line; the number of cycles it lasts. */
int32_t sound_speak(struct Session *s, uint32_t line);

void sound_preload_music(struct Session *s, uint32_t hash, int loop);
void sound_play_music(struct Session *s, uint32_t hash, int loop);
void sound_fade_music(struct Session *s);
int  sound_music_playing(const Sound *snd);

#endif
