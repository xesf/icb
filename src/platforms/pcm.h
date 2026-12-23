/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * platforms/pcm.h
 *
 * Sound for the backends whose system asks for 16-bit frames: the game's
 * own mixer (platform_audio_set_source) and the lock it is changed under.
 * The backend opens the device and calls pcm_render on its audio thread.
 */
#ifndef PLATFORMS_PCM_H
#define PLATFORMS_PCM_H

#include <stdint.h>

/* Interleaved stereo at `rate`; silence when there is no source. */
void pcm_render(int16_t *out, int frames, int rate);

#endif
