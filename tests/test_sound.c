/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The mixer, and the life of sound effects and music, with made-up files. */
#include "../src/core/hash.h"
#include "../src/game/session.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK(c) do { if (!(c)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static Session s;
static GameState g;
static Mixer mixer;
static ObjectLogic logic[2];

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

/* A mono 16 bit file at 1000 a second, all samples 16384. */
static uint8_t *make_wav(uint32_t samples)
{
    uint8_t *p = calloc(1, 44 + 2 * samples);
    uint32_t i;

    memcpy(p, "RIFF....WAVEfmt ", 16);
    put32(p + 16, 16);
    p[20] = p[22] = 1;
    put32(p + 24, 1000);
    put32(p + 28, 2000);
    p[32] = 2;
    p[34] = 16;
    memcpy(p + 36, "data", 4);
    put32(p + 40, 2 * samples);
    for (i = 0; i < samples; i++)
        p[45 + 2 * i] = 0x40;
    return p;
}

static void test_mixer(void)
{
    static float out[2 * 100];
    Wav w;
    uint8_t *f = make_wav(50);

    CHECK(wav_parse(&w, f, 144) && w.rate == 1000 && w.bytes == 100 && w.data == 44 && w.bits == 16);
    CHECK(!wav_parse(&w, f, 20) && !wav_parse(&w, f, 4));
    f[20] = 2;   /* not plain PCM */
    CHECK(!wav_parse(&w, f, 144));
    f[20] = 1;
    CHECK(mixer_play(&mixer, 3, f, 144, 0, 0));
    mixer_pan(&mixer, 3, 2000);   /* right: the left is 20 dB down */
    mixer_render(&mixer, out, 100, 1000);
    CHECK(fabsf(out[0] - 0.05f) < 1e-4f && fabsf(out[1] - 0.5f) < 1e-4f);
    CHECK(out[99] > 0.4f && out[100] == 0.0f && !mixer.voice[3].playing);

    CHECK(mixer_play(&mixer, 3, make_wav(50), 144, 0, 1));
    mixer_rate(&mixer, 3, 3000);
    mixer_render(&mixer, out, 100, 1000);
    CHECK(out[199] > 0.4f && mixer.voice[3].playing);
    mixer_pause(&mixer, 1);
    mixer_render(&mixer, out, 100, 1000);
    CHECK(out[0] == 0.0f);
    mixer_pause(&mixer, 0);
    mixer_volume(&mixer, 3, MIXER_SILENCE);
    mixer_render(&mixer, out, 100, 1000);
    CHECK(out[1] == 0.0f);
    mixer_close(&mixer);
    CHECK(!mixer_play(&mixer, 3, NULL, 0, 0, 0));
}

/* A list with one record, "beep": loud throughout, 1 second long. */
static uint8_t list[64 + 16 + 80];

static void frame(void)
{
    sound_cycle(&s);
    sound_advance(&g.sound, FRAME_MS);
}

static void test_effects(void)
{
    uint8_t *r = list + 80;
    SoundEffect *e = g.sound.effect;
    float at[3] = { 0, 0, 0 };
    int i;

    s.game = &g;
    s.count = 2;
    s.logic = logic;
    s.player_id = -1;
    cameras_reset(&s.cameras);
    hearing_reset(&g.hearing, 0);
    sound_init(&g.sound, NULL);
    CHECK(g.sound.speech_volume == 128 && g.sound.effect[127].object == -1);

    memset(r, 0, 80);
    put32(r + 12, 127);
    r[16] = r[36] = 1;
    put32(r + 40, 128);
    put32(r + 48, 200);
    put32(r + 52, 1000);
    r[56] = 60;
    memcpy(r + 60, "beep", 5);
    s.sfx[0].data = list;
    s.sfx[0].len = sizeof(list);
    s.sfx[0].count = 1;
    put32(list + 64, 80);
    put32(list + 68, 0);
    put32(list + 72, hash_string("beep"));
    put32(list + 76, 80);
    CHECK(hearing_find_sfx(&s, hash_string("beep")) == r);

    /* Without a place: starts in its first cycle, on the third channel. */
    sound_flat(&s, "beep", "tune", 127, -5);
    CHECK(e->object == SOUND_NOBODY && e->position == -1 && e->speed == 0x200000 / 1280);
    frame();
    CHECK(e->channel == 2 && e->position == 1 && e->level == 125 && e->pan == -5);
    /* A second and a bit later it ends, and its channel is let go after
     * fading: 14 cycles, then 125 in steps of 48. */
    for (i = 0; i < 14; i++)
        frame();
    CHECK(e->object == SOUND_NOBODY);
    for (i = 0; i < 7; i++)
        frame();
    CHECK(e->object == -1 && g.sound.channels == 0);

    /* Nobody near: it runs without a channel, and is freed at its end. */
    sound_at_point(&s, 1, "beep", "tune", at, 2);
    CHECK(e->start == -3);
    frame();
    CHECK(e->channel == -1);
    sound_stop(&s, 0, "tune");
    CHECK(e->object == 1);
    sound_stop(&s, 1, "tune");
    CHECK(e->object == -1);

    /* 22 channels; more effects without a place take none from another. */
    for (i = 0; i < 24; i++)
        sound_flat(&s, "beep", "tune", 127, 0);
    frame();
    CHECK(g.sound.effect[21].channel == 23 && g.sound.effect[22].channel == -1);
    sound_stop(&s, 0, "tune");
    CHECK(g.sound.effect[21].ending && g.sound.effect[22].object == -1);
    sound_stop_all(&g.sound);
    CHECK(g.sound.channels == 0 && g.sound.effect[21].object == -1);
    sound_flat(&s, "no such", "tune", 127, 0);
    CHECK(e->object == -1);

    /* The effects go down under a conversation, but not in El Dorado. */
    s.speech.c.count = 2;
    frame();
    frame();
    CHECK(g.sound.master == 48);
    g.el_dorado = 1;
    frame();
    frame();
    CHECK(g.sound.master == 127);
    g.el_dorado = 0;
    s.speech.c.count = 0;
}

static void test_music(void)
{
    SoundStream *m = &g.sound.music;
    int i;

    /* As if one were playing: it fades in ten ticks. */
    m->key = 1;
    m->left = 60000;
    sound_fade_music(&s);
    CHECK(m->fade_ticks == 10 && m->fade_step == 11);
    for (i = 0; i < 10; i++)
        sound_advance(&g.sound, 100);
    CHECK(sound_music_playing(&g.sound));
    sound_advance(&g.sound, 100);
    CHECK(!sound_music_playing(&g.sound) && m->fade_ticks == 0);
    /* Music that is not there changes nothing. */
    sound_play_music(&s, 77, 0);
    CHECK(!sound_music_playing(&g.sound) && m->key == 1);
    CHECK(sound_speak(&s, 5) == 36);
}

int main(void)
{
    test_mixer();
    test_effects();
    test_music();
    if (failures == 0)
        printf("sound: all checks passed\n");
    return failures != 0;
}
