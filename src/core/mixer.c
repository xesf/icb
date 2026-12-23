/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * mixer.c
 *
 * The software mixer. See mixer.h.
 */
#include "mixer.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static uint32_t rd32(const uint8_t *p)
{
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* The original reads 36 bytes and then looks for "data"; the chunks are
 * walked here, which finds the same place in every file of both games. */
int wav_parse(Wav *w, const uint8_t *file, size_t size)
{
    size_t at = 12;
    int found = 0;

    memset(w, 0, sizeof(*w));
    if (size < 12 || memcmp(file, "RIFF", 4) || memcmp(file + 8, "WAVE", 4))
        return 0;
    while (size - at >= 8) {
        uint32_t n = rd32(file + at + 4);

        if (memcmp(file + at, "data", 4) == 0) {
            w->data = (uint32_t)(at + 8);
            w->bytes = n;
            break;
        }
        if (n > size - at - 8)
            return 0;
        if (memcmp(file + at, "fmt ", 4) == 0 && n >= 16) {
            const uint8_t *f = file + at + 8;

            found = f[0] == 1 && f[1] == 0;
            w->channels = f[2];
            w->rate = rd32(f + 4);
            w->bytes_per_second = rd32(f + 8);
            w->bits = f[14];
        }
        at += 8 + (size_t)n + (n & 1);
        if (at > size)
            return 0;
    }
    return found && w->data && w->rate && w->bytes_per_second && (w->channels == 1 || w->channels == 2) &&
           (w->bits == 8 || w->bits == 16);
}

static void hold(const Mixer *m, int on)
{
    if (m->lock)
        m->lock(on);
}

static float gain_of(int32_t volume)
{
    return volume <= MIXER_SILENCE ? 0.0f : (float)pow(10.0, volume / 2000.0);
}

/* DirectSound's pan turns down the far side only. */
static void set_gain(MixerVoice *v)
{
    int32_t left = v->volume - (v->pan > 0 ? v->pan : 0), right = v->volume + (v->pan < 0 ? v->pan : 0);

    v->gain[0] = gain_of(left);
    v->gain[1] = gain_of(right);
}

int mixer_play(Mixer *m, int voice, uint8_t *file, size_t size, int32_t volume, int loop)
{
    MixerVoice *v = &m->voice[voice], fresh;
    uint8_t *old;
    int ok;

    memset(&fresh, 0, sizeof(fresh));
    ok = file != NULL && wav_parse(&fresh.wav, file, size);
    if (ok) {
        if (fresh.wav.bytes > size - fresh.wav.data)
            fresh.wav.bytes = (uint32_t)(size - fresh.wav.data);
        fresh.file = file;
        fresh.rate = fresh.wav.rate;
        fresh.volume = volume;
        fresh.playing = 1;
        fresh.loop = loop != 0;
        set_gain(&fresh);
    } else {
        free(file);
        memset(&fresh, 0, sizeof(fresh));
    }
    hold(m, 1);
    old = v->file;
    *v = fresh;
    hold(m, 0);
    free(old);
    return ok;
}

void mixer_stop(Mixer *m, int voice)
{
    uint8_t *old;

    hold(m, 1);
    old = m->voice[voice].file;
    memset(&m->voice[voice], 0, sizeof(m->voice[voice]));
    hold(m, 0);
    free(old);
}

void mixer_volume(Mixer *m, int voice, int32_t volume)
{
    hold(m, 1);
    m->voice[voice].volume = volume;
    set_gain(&m->voice[voice]);
    hold(m, 0);
}

void mixer_pan(Mixer *m, int voice, int32_t pan)
{
    hold(m, 1);
    m->voice[voice].pan = pan;
    set_gain(&m->voice[voice]);
    hold(m, 0);
}

void mixer_rate(Mixer *m, int voice, uint32_t rate)
{
    hold(m, 1);
    m->voice[voice].rate = rate ? rate : m->voice[voice].wav.rate;
    hold(m, 0);
}

void mixer_pause(Mixer *m, int on)
{
    hold(m, 1);
    m->paused = on != 0;
    hold(m, 0);
}

void mixer_stream_open(Mixer *m, uint32_t rate, uint32_t channels)
{
    mixer_stream_close(m);
    hold(m, 1);
    m->stream.rate = rate;
    m->stream.channels = channels;
    m->stream.open = rate != 0 && channels != 0;
    hold(m, 0);
}

void mixer_stream_push(Mixer *m, const int16_t *sample, size_t count)
{
    MixerStream *s = &m->stream;
    size_t i;

    hold(m, 1);
    if (s->open && s->count + count > s->room) {
        size_t room = s->count + count + s->rate * s->channels;
        int16_t *fresh = malloc(room * sizeof(*fresh));

        if (fresh == NULL) {
            hold(m, 0);
            return;
        }
        for (i = 0; i < s->count; i++)
            fresh[i] = s->sample[(s->at + i) % s->room];
        free(s->sample);
        s->sample = fresh;
        s->room = room;
        s->at = 0;
    }
    for (i = 0; s->open && i < count; i++)
        s->sample[(s->at + s->count++) % s->room] = sample[i];
    hold(m, 0);
}

void mixer_stream_volume(Mixer *m, int32_t volume)
{
    hold(m, 1);
    m->stream_volume = volume;
    hold(m, 0);
}

void mixer_stream_close(Mixer *m)
{
    int16_t *old;

    hold(m, 1);
    old = m->stream.sample;
    memset(&m->stream, 0, sizeof(m->stream));
    hold(m, 0);
    free(old);
}

void mixer_close(Mixer *m)
{
    int i;

    mixer_stream_close(m);

    for (i = 0; i < MIXER_VOICES; i++)
        mixer_stop(m, i);
}

static float sample(const MixerVoice *v, uint32_t frame, uint32_t channel)
{
    const uint8_t *p = v->file + v->wav.data;
    uint32_t i = frame * v->wav.channels + channel;

    if (v->wav.bits == 8)
        return ((float)p[i] - 128.0f) / 128.0f;
    return (float)(int16_t)(p[2 * i] | p[2 * i + 1] << 8) / 32768.0f;
}

static void render_voice(MixerVoice *v, float *out, size_t frames, uint32_t rate)
{
    uint32_t count = v->wav.bytes / (v->wav.channels * v->wav.bits / 8), right = v->wav.channels - 1;
    double step = (double)v->rate / rate;
    size_t i;

    if (count == 0) {
        v->playing = 0;
        return;
    }
    for (i = 0; i < frames; i++) {
        uint32_t a, b;
        float t;

        if (v->at >= count) {
            if (!v->loop) {
                v->playing = 0;
                return;
            }
            v->at = fmod(v->at, count);
        }
        a = (uint32_t)v->at;
        b = a + 1 < count ? a + 1 : v->loop ? 0 : a;
        t = (float)(v->at - a);
        out[2 * i] += v->gain[0] * (sample(v, a, 0) * (1.0f - t) + sample(v, b, 0) * t);
        out[2 * i + 1] += v->gain[1] * (sample(v, a, right) * (1.0f - t) + sample(v, b, right) * t);
        v->at += step;
    }
}

static void render_stream(MixerStream *s, float *out, size_t frames, uint32_t rate)
{
    double step = (double)s->rate / rate;
    size_t i, right = s->channels - 1;

    for (i = 0; i < frames && s->count >= 2 * s->channels; i++) {
        float t = (float)s->part;
        size_t a = s->at, b = s->at + s->channels, n;

#define AT(k) ((float)s->sample[(k) % s->room] / 32768.0f)
        out[2 * i] = AT(a) * (1.0f - t) + AT(b) * t;
        out[2 * i + 1] = AT(a + right) * (1.0f - t) + AT(b + right) * t;
#undef AT
        s->part += step;
        n = (size_t)s->part;
        s->part -= (double)n;
        n *= s->channels;
        if (n > s->count)
            n = s->count;
        s->at = (s->at + n) % s->room;
        s->count -= n;
    }
}

void mixer_render(Mixer *m, float *out, size_t frames, uint32_t rate)
{
    size_t i;

    memset(out, 0, 2 * frames * sizeof(*out));
    if (!m->paused && m->stream.open) {
        float gain = gain_of(m->stream_volume);

        render_stream(&m->stream, out, frames, rate);
        for (i = 0; i < 2 * frames; i++)
            out[i] *= gain;
    }
    for (i = 0; i < MIXER_VOICES; i++)
        if (m->voice[i].playing && m->voice[i].rate && (i == MIXER_MENU || (!m->paused && !m->stream.open)))
            render_voice(&m->voice[i], out, frames, rate);
    for (i = 0; i < 2 * frames; i++)
        out[i] = out[i] > 1.0f ? 1.0f : out[i] < -1.0f ? -1.0f : out[i];
}
