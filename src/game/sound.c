/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * sound.c
 *
 * Playing sound effects, speech and music. See sound.h and
 * docs/engine/sound.md.
 */
#include "sound.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../core/clu.h"
#include "../core/files.h"
#include "../core/hash.h"
#include "../core/random.h"
#include "hearing.h"
#include "session.h"

#define END          0x4000   /* a position: the end of the effect */
#define FADE_CYCLE   48       /* taken off an ending effect, and off the master */
#define UNHEARD_LINE 36       /* cycles, with speech turned off */
/* 0x472560: cycles for each second of a recording, a little more than
 * the 14.3 that pass in one. */
#define SPEECH_CYCLES_PER_SECOND 14.58f
#define FADE_TICKS   10

static int32_t rd32(const uint8_t *p)
{
    return (int32_t)(p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24);
}

static int32_t clamp(int32_t v, int32_t low, int32_t high)
{
    return v < low ? low : v > high ? high : v;
}

/* --- files ----------------------------------------------------------- */

/* 0x471fb0: finds a file in a cluster by hash. Where it starts and its
 * size; 0 if it is not there. */
static int find_file(const char *cluster, uint32_t hash, uint32_t *offset, uint32_t *size)
{
    FILE *f = file_open(cluster);
    const CluEntry *e = NULL;
    Clu clu;

    if (f == NULL)
        return 0;
    if (clu_read(&clu, f) == CLU_OK) {
        if ((e = clu_find(&clu, hash)) != NULL) {
            *offset = e->offset;
            *size = e->size;
        }
        clu_free(&clu);
    }
    fclose(f);
    return e != NULL;
}

static uint8_t *read_part(const char *cluster, uint32_t offset, uint32_t size)
{
    FILE *f = file_open(cluster);
    uint8_t *p;

    if (f == NULL)
        return NULL;
    p = malloc(size ? size : 1);
    if (p != NULL && (fseek(f, (long)offset, SEEK_SET) != 0 || fread(p, 1, size, f) != size)) {
        free(p);
        p = NULL;
    }
    fclose(f);
    return p;
}

/* A recording's format, from the start of its file. */
static int read_format(const char *cluster, uint32_t offset, uint32_t size, Wav *wav)
{
    uint32_t n = size < 1024 ? size : 1024;
    uint8_t *p = read_part(cluster, offset, n);
    int ok = p != NULL && wav_parse(wav, p, n);

    free(p);
    if (ok && wav->bytes > size - wav->data)
        wav->bytes = size - wav->data;
    return ok;
}

static void cluster_path(const Session *s, const char *name, char *out, size_t size)
{
    snprintf(out, size, "%s/g/%s.clu", s->root, name);
}

/* --- volumes --------------------------------------------------------- */

void sound_init(Sound *snd)
{
    Mixer *mixer = snd->mixer;
    size_t i;

    memset(snd, 0, sizeof(*snd));
    snd->mixer = mixer;
    for (i = 0; i < SOUND_MAX; i++)
        snd->effect[i].object = snd->effect[i].channel = -1;
    snd->master = 127;
    /* As both games are installed; options_read has the player's. */
    snd->music_volume = 100;
    snd->speech_volume = 128;
    snd->effects_volume = 120;
    snd->ready = 1;
}

/* --- effects --------------------------------------------------------- */

/* 0x46fec0: a curve, a cube of t (0..127), each term scaled so that it
 * stays within 32 bits. */
static int32_t curve(const uint8_t *k, int32_t t)
{
    int32_t a = rd32(k), b = rd32(k + 4), c = rd32(k + 8), d = rd32(k + 12);
    int64_t cube, square, m = llabs((long long)a), n = llabs((long long)b);
    int32_t t3 = t * t * t, t2 = t * t;

    if (m < 128)
        cube = (int64_t)t3 * a / 0x200000;
    else if (m < 0x4000)
        cube = (int64_t)a * (t3 / 128) / 0x4000;
    else if (m < 0x200000)
        cube = (int64_t)(t3 / 128) * (a / 128) / 128;
    else
        cube = (int64_t)(a / 0x4000) * (t3 / 128);
    if (n < 0x4000)
        square = (int64_t)t2 * b / 0x4000;
    else if (n < 0x200000)
        square = (int64_t)(b / 128) * (t2 / 128);
    else
        square = (int64_t)t2 * (b / 0x4000);
    return (int32_t)(d + cube + square + (int64_t)t * c / 128);
}

/* Where in a curve that repeats `times` a position is, 0..127. */
static int32_t phase(int32_t position, int32_t times)
{
    return (int32_t)(((uint32_t)position * (uint32_t)times) & 0x3FFF) >> 7;
}

/* The table at 0x4a5d08: 128 times the root of v / 128, rounded down (a
 * little too low for three whole roots). */
static int32_t loudness_of(int32_t v)
{
    int32_t r = 0;

    if (v >= 127)
        return 127;
    if (v <= 0)
        return 0;
    while ((r + 1) * (r + 1) <= v * 128)
        r++;
    return v == 18 || v == 72 || v == 98 ? r - 1 : r;
}

/* 0x482e30 and 0x483bc0: 0..127 to hundredths of a decibel. */
static int32_t decibels(int32_t v)
{
    return v <= 0 ? MIXER_SILENCE : v >= 127 ? 0 : 20 * (v - 127);
}

/* 0x4724c0. */
static void set_level(const Sound *snd, const SoundEffect *e, int32_t v, int32_t pan)
{
    if (snd->mixer == NULL)
        return;
    v = v > 127 ? 127 : snd->effects_volume * loudness_of(v) >> 7;
    mixer_volume(snd->mixer, e->channel, decibels(v));
    mixer_pan(snd->mixer, e->channel, pan <= -128 ? -10000 : pan >= 128 ? 10000 : 10 * pan);
}

/* 0x4724a0, and the channel is free again. */
static void drop_channel(Sound *snd, SoundEffect *e)
{
    if (snd->mixer)
        mixer_stop(snd->mixer, e->channel);
    snd->channels &= ~((uint32_t)1 << e->channel);
    e->channel = -1;
}

/* 0x470260: an ending effect gets quieter by 48 a cycle. */
static void fade_out(Sound *snd, SoundEffect *e)
{
    if (!e->ending)
        return;
    if (e->channel != -1 && e->level != 0) {
        e->level = e->level - FADE_CYCLE < 0 ? 0 : e->level - FADE_CYCLE;
        set_level(snd, e, e->level, e->pan);
        return;
    }
    if (e->channel != -1)
        drop_channel(snd, e);
    e->ending = 0;
    if (e->finished)
        e->object = -1;
}

/* 0x470760 */
static void detune(SoundEffect *e)
{
    int32_t range = rd32(e->sfx + 44);

    e->detune = range ? (int32_t)((uint32_t)(msvc_rand() % (int32_t)((uint32_t)range << 8)) - ((uint32_t)range << 7))
                      : 0;
}

/* Part of 0x470350: a pitch, 1536 an octave, on a rate. The original has
 * the 192 steps of an octave in tables (0x4a5b88 up, 0x4a5c48 down). */
static uint32_t pitched(uint32_t rate, int32_t pitch)
{
    int32_t factor = 4096, step;

    for (; pitch >= 1536; pitch -= 1536)
        factor = (int32_t)((uint32_t)factor * 2);
    for (; pitch <= -1536; pitch += 1536)
        factor >>= 1;
    step = pitch / 8;
    if (step)
        factor = (int32_t)((uint32_t)factor * (uint32_t)(int32_t)(128.0 * pow(2.0, step / 192.0))) / 128;
    return (uint32_t)((int32_t)((uint32_t)factor * rate) / 4096);
}

/* 0x4722f0: the recording starts. */
static void start_recording(Session *s, const SoundEffect *e)
{
    Mixer *m = s->game->sound.mixer;
    const char *name = (const char *)e->sfx + (int8_t)e->sfx[56];
    char path[600], file[128];
    uint32_t offset, size;
    MixerVoice *v;
    int32_t volume, pan;
    uint32_t rate;

    if (m == NULL)
        return;
    snprintf(file, sizeof(file), "%s.wav", name);
    cluster_path(s, "samples", path, sizeof(path));
    if (!find_file(path, hash_string(file), &offset, &size)) {
        fprintf(stderr, "couldn't find %s in the samples\n", file);
        return;
    }
    v = &m->voice[e->channel];
    volume = v->volume;
    pan = v->pan;
    rate = v->rate;
    if (!mixer_play(m, e->channel, read_part(path, offset, size), size, MIXER_SILENCE, e->sfx[58] & 1))
        return;
    mixer_rate(m, e->channel, rate);
    mixer_pan(m, e->channel, pan);
    mixer_volume(m, e->channel, volume);
}

/* 0x470350: the effect's position, pitch and volume this cycle. */
static void update_effect(Session *s, SoundEffect *e, int32_t volume, int32_t pan)
{
    Sound *snd = &s->game->sound;
    const uint8_t *sfx = e->sfx;
    int32_t level;
    uint32_t rate;
    int32_t envelope;

    if (e->object == -1)
        return;
    if (sfx[59] && e->position > e->next_detune) {
        detune(e);
        e->next_detune += 0x3FFF / (int8_t)sfx[59];
    }
    if (e->position > END) {
        if (sfx[58] & 2) {   /* it repeats; a looped recording goes on */
            e->next_detune = 0;
            if (e->channel == -1 || sfx[58] & 1) {
                e->position -= END;
                if (e->position <= 0)
                    e->position = 1;
            } else {
                e->position = 0;
            }
        } else {
            e->position = END - 1;
            if (e->channel == -1)
                e->object = -1;
            else
                e->ending = e->finished = 1;
        }
    }
    if (e->position < 0)
        e->position++;
    if (e->channel == -1 || e->position < 0)
        return;
    rate = pitched(e->base_rate, e->detune + curve(sfx + 20, phase(e->position, (int8_t)sfx[36])));
    if (rate != e->rate) {
        e->rate = rate;
        if (snd->mixer)   /* 0x482ef0, 0x482ba0 */
            mixer_rate(snd->mixer, e->channel, rate == 0 ? 0 : rate < 100 ? 100 : rate > 90000 ? 90000 : rate);
    }
    envelope = clamp(curve(sfx, phase(e->position, (int8_t)sfx[16])), -0x8000, 0x7FFF);
    level = e->ending ? e->level
                      : clamp(snd->master * (volume * envelope / 128) / 128, 0, 127);
    /* One that ends before it was heard has no level yet (0xFFFF), and the
     * original's sum overflows; it is silent here. */
    if (level <= 127)
        snd->loudness += level * level;
    if (level != e->level || pan != e->pan) {
        e->level = level;
        e->pan = pan;
        set_level(snd, e, level * (int8_t)e->volume / 128, pan);
    }
    if (e->position == 0) {
        e->position = 1;
        start_recording(s, e);
    }
}

static void object_place(const Session *s, int32_t id, float at[3])
{
    const ObjectLogic *L = &s->logic[id];

    if (L->image_type == 1 && L->mega) {
        at[0] = L->mega->x;
        at[1] = L->mega->y;
        at[2] = L->mega->z;
    } else {
        at[0] = L->prop_x;
        at[1] = L->prop_y;
        at[2] = L->prop_z;
    }
}

/* 0x470a00: a character's sound goes where it goes. */
static void follow(const Session *s, SoundEffect *e)
{
    float at[3];

    if (!e->follows || e->object < 0 || (uint32_t)e->object >= s->count)
        return;
    object_place(s, e->object, at);
    e->x = at[0] + e->offset[0];
    e->y = at[1] + e->offset[1];
    e->z = at[2] + e->offset[2];
}

/* 0x470aa0: how loud the effect is to the player (or whoever is watched)
 * and from which side: its place across the picture, 64 at the edges. */
static void place(Session *s, SoundEffect *e, int32_t *volume, int32_t *pan)
{
    int32_t ear = s->game->watch ? s->game->watch : s->player_id;
    float at[3], film[3];

    *volume = *pan = 0;
    if (e->object == SOUND_NOBODY) {
        *volume = (int32_t)e->z;
        *pan = (int32_t)e->x;
        return;
    }
    follow(s, e);
    if (ear < 0 || (uint32_t)ear >= s->count)
        return;   /* "no live player - must stop" */
    *volume = hearing_volume(s, ear, (int32_t)(int64_t)e->x, (int32_t)(int64_t)e->y, (int32_t)(int64_t)e->z, e->sfx);
    if (!s->cameras.set.loaded)
        return;
    at[0] = e->x;
    at[1] = e->y;
    at[2] = e->z;
    camera_world_to_film(&s->cameras.set, at, film);
    film[0] = film[0] < -320.0f ? -320.0f : film[0] > 320.0f ? 320.0f : film[0];
    *pan = (int32_t)(film[0] * 128.0f) / 640;
}

/* 0x470e40: the channel of the effect farthest from the player, if that
 * is farther than this one. Those of nobody are never taken. */
static int32_t take_channel(Session *s, const SoundEffect *e)
{
    Sound *snd = &s->game->sound;
    float ear[3] = { 0, 0, 0 };
    double far2 = 0.0;
    int i, farthest = -1;
    int32_t channel;

    if (e->object != SOUND_NOBODY) {
        double dx, dy, dz;

        if (s->player_id >= 0)
            object_place(s, s->player_id, ear);
        dx = e->x - ear[0];
        dy = e->y - ear[1];
        dz = e->z - ear[2];
        far2 = dx * dx + dy * dy + dz * dz;
    }
    for (i = 0; i < SOUND_MAX; i++) {
        SoundEffect *o = &snd->effect[i];
        double dx, dy, dz, d2;

        if (o->channel == -1 || o->object == SOUND_NOBODY)
            continue;
        follow(s, o);
        dx = o->x - ear[0];
        dy = o->y - ear[1];
        dz = o->z - ear[2];
        d2 = dx * dx + dy * dy + dz * dz;
        if (d2 > far2) {
            far2 = d2;
            farthest = i;
        }
    }
    if (farthest < 0)
        return -1;
    channel = snd->effect[farthest].channel;
    snd->effect[farthest].channel = -1;
    return channel;
}

/* 0x470680: the effect can be heard, so it needs a channel. Of the 24
 * the first two are never given out (0x4701d0). */
static void need_channel(Session *s, SoundEffect *e)
{
    Sound *snd = &s->game->sound;
    int32_t i;

    if (e->channel != -1)
        return;
    for (i = 2; i < MIXER_EFFECTS; i++)
        if (!(snd->channels & (uint32_t)1 << i))
            break;
    if (i == MIXER_EFFECTS && (i = take_channel(s, e)) == -1) {
        fprintf(stderr, "Can't find a free channel to play sound\n");
        return;
    }
    if (snd->mixer)
        mixer_stop(snd->mixer, i);
    snd->channels |= (uint32_t)1 << i;
    e->channel = i;
    e->level = 0xFFFF;
    e->rate = 0xFFFF;
    e->position = e->start;
    e->start = -1;
}

/* The master volume's goal: In Cold Blood turns the effects down during a
 * conversation, and more under the Remora. */
static int32_t master_goal(const Session *s)
{
    if (s->game->el_dorado)
        return 127;
    if (s->speech.c.count > 0 && s->game->sound.speech_volume > 0)
        return 48;
    return s->remora.up ? 24 : 127;
}

/* 0x470cf0 */
void sound_cycle(Session *s)
{
    Sound *snd = &s->game->sound;
    int32_t goal;
    int i;

    if (!snd->ready)
        return;
    snd->loudness = 0;
    for (i = 0; i < SOUND_MAX; i++) {
        SoundEffect *e = &snd->effect[i];
        int32_t volume, pan;

        fade_out(snd, e);
        if (e->object == -1)
            continue;
        place(s, e, &volume, &pan);
        if (volume > 0)
            need_channel(s, e);
        else if (e->channel != -1)
            e->ending = 1;   /* 0x470710 */
        update_effect(s, e, volume, pan);
    }
    snd->loudness = clamp(100 * snd->loudness / 0x4000, 0, 100);
    goal = master_goal(s);
    if (snd->master > goal)
        snd->master = snd->master - FADE_CYCLE < goal ? goal : snd->master - FADE_CYCLE;
    else if (snd->master < goal)
        snd->master = snd->master + FADE_CYCLE > goal ? goal : snd->master + FADE_CYCLE;
}

/* 0x471010 and 0x4707a0: a new effect, not placed yet. NULL when all 128
 * are in use, or the lists have no such effect (the original then goes
 * on with a bad record). */
static SoundEffect *new_effect(Session *s, uint32_t hash, const char *sfx, const char *name, int32_t wait,
                               int32_t volume)
{
    Sound *snd = &s->game->sound;
    const uint8_t *record;
    SoundEffect *e;
    char path[600], file[128];
    uint32_t offset, size;
    int32_t length;
    Wav wav;
    int i;

    if (!snd->ready)
        return NULL;
    record = hearing_find_sfx(s, hash ? hash : hash_string(sfx));
    if (record == NULL) {
        fprintf(stderr, "sfx %s(%08x) is not found in session or mission\n", sfx ? sfx : "", hash);
        return NULL;
    }
    for (i = 0; i < SOUND_MAX && snd->effect[i].object != -1; i++)
        ;
    if (i == SOUND_MAX) {
        fprintf(stderr, "No free sounds! %s\n", sfx ? sfx : "");
        return NULL;
    }
    e = &snd->effect[i];
    memset(e, 0, sizeof(*e));
    e->object = e->channel = e->position = -1;
    e->name = hash_string(name);
    e->sfx = record;
    length = 10 * rd32(record + 40);   /* in 1/128 of a second, for ticks of a tenth */
    e->speed = length ? 0x200000 / length : END;
    snprintf(file, sizeof(file), "%s.wav", (const char *)record + (int8_t)record[56]);
    cluster_path(s, "samples", path, sizeof(path));
    if (find_file(path, hash_string(file), &offset, &size) && read_format(path, offset, size, &wav))   /* 0x472140 */
        e->base_rate = wav.rate;
    detune(e);
    e->volume = (uint8_t)volume;
    e->start = -1 - wait;   /* 0x4710c0 */
    return e;
}

/* 0x4708a0 */
void sound_from_object(Session *s, int32_t id, uint32_t hash, const char *sfx, const char *name, const float offset[3],
                       int32_t wait, int32_t volume)
{
    SoundEffect *e;
    float at[3];

    if (id < 0 || (uint32_t)id >= s->count)
        return;
    if ((e = new_effect(s, hash, sfx, name, wait, volume)) != NULL) {
        if (offset)
            memcpy(e->offset, offset, sizeof(e->offset));
        e->object = id;
        e->follows = s->logic[id].image_type == 1;
        object_place(s, id, at);
        e->x = at[0];
        e->y = at[1];
        e->z = at[2];
    }
    hearing_object_sound(s, id, hash, sfx, name);
}

/* 0x4709b0 */
void sound_at_point(Session *s, int32_t id, const char *sfx, const char *name, const float at[3], int32_t wait)
{
    SoundEffect *e = new_effect(s, 0, sfx, name, wait, 127);

    if (e == NULL)
        return;
    e->object = id;
    e->x = at[0];
    e->y = at[1];
    e->z = at[2];
}

/* 0x471400 */
void sound_flat(Session *s, const char *sfx, const char *name, int32_t volume, int32_t pan)
{
    float at[3] = { 0, 0, 0 };

    at[0] = (float)pan;
    at[2] = (float)volume;
    sound_at_point(s, SOUND_NOBODY, sfx, name, at, 0);
}

/* 0x471440, with 0x470740 */
void sound_stop(Session *s, int32_t id, const char *name)
{
    uint32_t hash = hash_string(name);
    int i;

    for (i = 0; i < SOUND_MAX; i++) {
        SoundEffect *e = &s->game->sound.effect[i];

        if (e->name != hash || e->object == -1 || (e->object != id && e->object != SOUND_NOBODY))
            continue;
        if (e->channel == -1)
            e->object = -1;
        else
            e->ending = e->finished = 1;
    }
}

/* 0x4714c0 */
void sound_stop_all(Sound *snd)
{
    int i;

    if (!snd->ready)
        return;
    for (i = 0; i < SOUND_MAX; i++) {
        memset(&snd->effect[i], 0, sizeof(snd->effect[i]));
        snd->effect[i].object = snd->effect[i].channel = -1;
    }
    snd->channels = 0;
    if (snd->mixer)
        for (i = 0; i < MIXER_EFFECTS; i++)
            mixer_stop(snd->mixer, i);
}

/* --- time ------------------------------------------------------------ */

/* 0x483500, ED 0x47be20: a fade is ten ticks long, the sound falling
 * below what the original calls silence on the way. */
static void music_tick(Sound *snd)
{
    SoundStream *m = &snd->music;

    if (m->key == 0 || m->fade_step == 0)
        return;
    if (m->fade_ticks == 0) {
        m->left = 0;
        m->fade_step = 0;
        if (snd->mixer)
            mixer_stop(snd->mixer, MIXER_MUSIC);
        return;
    }
    m->volume -= 20 * m->fade_step;   /* 0x483700 */
    if (m->volume < -2540)
        m->volume = MIXER_SILENCE;
    if (snd->mixer)
        mixer_volume(snd->mixer, MIXER_MUSIC, m->volume);
    m->fade_ticks--;
}

static void stream_advance(SoundStream *t, int32_t ms)
{
    if (t->left == 0 || t->loop)
        return;
    t->left = t->left > ms ? t->left - ms : 0;
}

void sound_advance(Sound *snd, int32_t ms)
{
    int i;

    if (!snd->ready)
        return;
    stream_advance(&snd->music, ms);
    stream_advance(&snd->speech, ms);
    for (snd->clock += ms; snd->clock >= SOUND_TICK_MS; snd->clock -= SOUND_TICK_MS) {
        for (i = 0; i < SOUND_MAX; i++) {   /* 0x470cd0, 0x470640 */
            SoundEffect *e = &snd->effect[i];

            if (e->object != -1 && e->position >= 0)
                e->position += e->speed;
        }
        music_tick(snd);
    }
}

/* --- speech and music ------------------------------------------------- */

/* Loads a recording of a cluster into a stream, and starts it unless it
 * is only to be ready. 0 if there is none. */
static int stream_load(Sound *snd, SoundStream *t, int voice, const char *path, uint32_t hash, int32_t volume, int loop,
                       int start)
{
    uint32_t offset, size;
    Wav wav;

    if (!find_file(path, hash, &offset, &size) || !read_format(path, offset, size, &wav))
        return 0;
    t->key = hash;
    t->seconds = (double)wav.bytes / wav.bytes_per_second;
    t->loop = (uint8_t)loop;
    t->volume = decibels(volume);
    t->left = start ? (int32_t)(t->seconds * 1000.0) + 1 : 0;
    if (snd->mixer) {
        if (start)
            mixer_play(snd->mixer, voice, read_part(path, offset, size), size, t->volume, loop);
        else
            mixer_stop(snd->mixer, voice);
    }
    return 1;
}

/* 0x472560: a line of the session's speech, or of the game's; else the
 * recording "unavail". */
int32_t sound_speak(Session *s, uint32_t line)
{
    Sound *snd = &s->game->sound;
    char path[600];

    if (!snd->ready || snd->speech_volume <= 0)
        return UNHEARD_LINE;
    snprintf(path, sizeof(path), "%s/speech.clu", s->dir);
    if (!stream_load(snd, &snd->speech, MIXER_SPEECH, path, line, snd->speech_volume, 0, 1)) {
        cluster_path(s, "speech", path, sizeof(path));
        if (!stream_load(snd, &snd->speech, MIXER_SPEECH, path, line, snd->speech_volume, 0, 1) &&
            !stream_load(snd, &snd->speech, MIXER_SPEECH, path, hash_string("unavail"), snd->speech_volume, 0, 1))
            return UNHEARD_LINE;
    }
    return (int32_t)ceil(snd->speech.seconds * (double)SPEECH_CYCLES_PER_SECOND);
}

int sound_music_playing(const Sound *snd)
{
    return snd->music.left > 0;
}

/* 0x483680, ED 0x47bfc0. */
void sound_fade_music(Session *s)
{
    Sound *snd = &s->game->sound;

    if (snd->music.fade_ticks != 0 || !sound_music_playing(snd))
        return;
    snd->music.fade_ticks = FADE_TICKS;
    snd->music.fade_step = snd->music_volume / FADE_TICKS + 1;
}

/* Part of 0x44a760: the menu changed the volumes; the music, the line and
 * the movie that play now take theirs at once. A movie has the music's. */
void sound_volumes_changed(Sound *snd)
{
    snd->music.volume = decibels(snd->music_volume);
    snd->speech.volume = decibels(snd->speech_volume);
    if (snd->mixer == NULL)
        return;
    mixer_volume(snd->mixer, MIXER_MUSIC, snd->music.volume);
    mixer_volume(snd->mixer, MIXER_SPEECH, snd->speech.volume);
    mixer_stream_volume(snd->mixer, snd->music.volume);
}

/* 0x449d60 and 0x449db0, loaded by 0x449e00: the two sounds of the menus. */
void sound_menu(Sound *snd, const char *root, int chose)
{
    char path[600];
    uint32_t offset, size;

    if (!snd->ready || snd->mixer == NULL)
        return;
    snprintf(path, sizeof(path), "%s/g/samples.clu", root);
    if (find_file(path, hash_string(chose ? "options_choose.wav" : "options_select.wav"), &offset, &size))
        mixer_play(snd->mixer, MIXER_MENU, read_part(path, offset, size), size, decibels(snd->effects_volume), 0);
}

/* 0x42ab60 and 0x42ac70 (0x483560, 0x483610), ED 0x434fb0 and 0x4350b0:
 * music that is loaded already stays, at full volume again. */
static void music(Session *s, uint32_t hash, int loop, int start)
{
    Sound *snd = &s->game->sound;
    SoundStream *m = &snd->music;
    char path[600];

    if (!snd->ready || hash == 0)
        return;
    cluster_path(s, "music", path, sizeof(path));
    if (m->key == hash && !start) {
        m->loop = (uint8_t)loop;
        m->volume = decibels(snd->music_volume);
        if (snd->mixer)
            mixer_volume(snd->mixer, MIXER_MUSIC, m->volume);
        return;
    }
    if (m->key == hash && m->left > 0 && !s->game->el_dorado) {
        /* Playing already: it goes on from where it is. */
        m->volume = decibels(snd->music_volume);
        if (snd->mixer)
            mixer_volume(snd->mixer, MIXER_MUSIC, m->volume);
    } else if (!stream_load(snd, m, MIXER_MUSIC, path, hash, snd->music_volume, loop, start)) {
        fprintf(stderr, "music file %08x couldn't be found in cluster\n", hash);
        return;
    }
    if (start) {
        m->fade_step = 0;
        /* In Cold Blood leaves the count of a fade cut short as it is, and
         * then no later fade can start (0x483680). */
        if (s->game->el_dorado)
            m->fade_ticks = 0;
    }
}

void sound_preload_music(Session *s, uint32_t hash, int loop)
{
    music(s, hash, loop, 0);
}

void sound_play_music(Session *s, uint32_t hash, int loop)
{
    music(s, hash, loop, 1);
}
