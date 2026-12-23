/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * platforms/pcm.c
 *
 * See pcm.h.
 */
#include "pcm.h"

#include <stddef.h>

#include "../platform.h"

#ifdef _WIN32
#include <windows.h>
static CRITICAL_SECTION section;
static INIT_ONCE once = INIT_ONCE_STATIC_INIT;

static BOOL CALLBACK make_section(PINIT_ONCE o, PVOID a, PVOID *b)
{
    (void)o, (void)a, (void)b;
    InitializeCriticalSection(&section);
    return TRUE;
}

void platform_audio_lock(bool on)
{
    InitOnceExecuteOnce(&once, make_section, NULL, NULL);
    if (on)
        EnterCriticalSection(&section);
    else
        LeaveCriticalSection(&section);
}
#else
#include <pthread.h>
static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;

void platform_audio_lock(bool on)
{
    if (on)
        pthread_mutex_lock(&mutex);
    else
        pthread_mutex_unlock(&mutex);
}
#endif

static void (*source)(void *user, float *out, int frames, int rate);
static void *source_user;

void platform_audio_set_source(void (*fn)(void *user, float *out, int frames, int rate), void *user)
{
    platform_audio_lock(true);
    source = fn;
    source_user = user;
    platform_audio_lock(false);
}

void pcm_render(int16_t *out, int frames, int rate)
{
    static float mix[1024 * 2];

    while (frames > 0) {
        int i, n = frames > 1024 ? 1024 : frames;

        for (i = 0; i < n * 2; i++)
            mix[i] = 0.0f;
        platform_audio_lock(true);
        if (source != NULL)
            source(source_user, mix, n, rate);
        platform_audio_lock(false);
        for (i = 0; i < n * 2; i++) {
            float v = mix[i] < -1.0f ? -1.0f : mix[i] > 1.0f ? 1.0f : mix[i];

            *out++ = (int16_t)(v * 32767.0f);
        }
        frames -= n;
    }
}
