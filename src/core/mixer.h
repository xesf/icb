/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * mixer.h
 *
 * Mixes the game's sounds into one stereo stream. This is our own: the
 * original gives DirectSound a buffer for each sound (ICB 0x482870 to
 * 0x483fa0). Volumes and pans are DirectSound's, in hundredths of a
 * decibel, so that the levels come out the same.
 */
#ifndef ICB_MIXER_H
#define ICB_MIXER_H

#include <stddef.h>
#include <stdint.h>

#define MIXER_EFFECTS 24                    /* the sound effects' channels */
#define MIXER_MUSIC   MIXER_EFFECTS
#define MIXER_SPEECH  (MIXER_EFFECTS + 1)
#define MIXER_MENU    (MIXER_EFFECTS + 2)     /* heard over a movie and while the rest is paused */
#define MIXER_VOICES  (MIXER_EFFECTS + 3)
#define MIXER_SILENCE (-10000)

/* A PCM WAV file, or the start of one. */
typedef struct {
    uint32_t channels, rate, bits;
    uint32_t bytes_per_second;
    uint32_t data;    /* where the samples start */
    uint32_t bytes;   /* their size */
} Wav;

/* 0 if it is not a WAV this can play (8 or 16 bits, 1 or 2 channels). */
int wav_parse(Wav *w, const uint8_t *file, size_t size);

typedef struct {
    uint8_t *file;       /* owned */
    Wav      wav;
    double   at;         /* in frames */
    uint32_t rate;       /* played at */
    int32_t  volume, pan;
    float    gain[2];
    uint8_t  playing, loop;
} MixerVoice;

/* A sound that comes piece by piece: a movie's. */
typedef struct {
    int16_t *sample;     /* a ring */
    size_t   room, at, count;
    uint32_t rate, channels;
    double   part;       /* between two frames */
    uint8_t  open;
} MixerStream;

typedef struct {
    MixerVoice voice[MIXER_VOICES];
    MixerStream stream;
    int32_t    stream_volume;   /* kept from one stream to the next */
    uint8_t    paused;
    /* Held around every change when another thread calls mixer_render;
     * may be NULL. */
    void     (*lock)(int on);
} Mixer;

/* Takes the file over (it must come from malloc), even on failure. */
int  mixer_play(Mixer *m, int voice, uint8_t *file, size_t size, int32_t volume, int loop);
void mixer_stop(Mixer *m, int voice);
void mixer_volume(Mixer *m, int voice, int32_t volume);
void mixer_pan(Mixer *m, int voice, int32_t pan);      /* below 0: to the left */
void mixer_rate(Mixer *m, int voice, uint32_t rate);   /* 0: its own */
void mixer_pause(Mixer *m, int on);
/* While a stream is open only it and the menu are heard; the other voices
 * wait. */
void mixer_stream_open(Mixer *m, uint32_t rate, uint32_t channels);
void mixer_stream_push(Mixer *m, const int16_t *sample, size_t count);   /* counting each channel */
void mixer_stream_volume(Mixer *m, int32_t volume);
void mixer_stream_close(Mixer *m);
void mixer_close(Mixer *m);
/* Stereo frames, -1 to 1. Does not take the lock. */
void mixer_render(Mixer *m, float *out, size_t frames, uint32_t rate);

#endif
