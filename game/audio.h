/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - sound output: a mixer with 3D sources for stereo, 5.1 and 7.1, and the music. audio.c is the only file
 * that knows the sound API (WASAPI). Distances are the engine's units (0.1 m). Works without a device (silently). */
#ifndef N2_AUDIO_H
#define N2_AUDIO_H

#include <stddef.h>

void audio_start(void);                                  /* opens the default device, follows when it changes */
void audio_quit(void);
int  audio_load(const char *path);                       /* a WAV of the game: handle or -1 */

enum { AUDIO_PLACED = 2 };                               /* mode: placed in space; anything else = left and right */
int  audio_play(int sound, int loop, int mode, float volume);    /* channel or -1 */
int audio_busy(int *played);              /* voices at work; played: so many were started */
void audio_stop(int ch);
void audio_volume(int ch, float v);
void audio_pan(int ch, float pan);                       /* -1 .. 1 */
void audio_pitch(int ch, float ratio);                   /* relative to 22050 Hz, as the original has it */
void audio_range(int ch, float metres);                  /* full volume up to here, then 1 / distance */
void audio_mode(int ch, int mode);
void audio_place(int ch, const float *pos, const float *vel);            /* vel in metres per second */
void audio_listener(const float *pos, const float *right, const float *fwd, const float *vel);
void audio_update(void);                                 /* makes the calls since the last one heard */
void audio_echo(int on);                                 /* in tunnels */
void audio_silence(void);                                /* ends all channels */
void audio_pause(int on);                                /* holds all channels, not the music */

void audio_levels(int effects, int music);               /* 0 .. 100 */
void audio_music(const char *const *files, int n);       /* plays them in random order (WAV, and what Windows decodes: MP3, WMA, M4A, FLAC); none = stop */
void audio_music_step(void);                             /* once a frame: next track */

void audio_clip(const void *pcm, size_t n, int channels, int rate, int bits);       /* sound of a video; the memory stays the caller's; NULL = stop */

void audio_format(int channels, int rate);               /* without a device, for checks */
void audio_render(float *out, int frames);               /* interleaved */
const char *audio_device(void);                          /* "stereo", "5.1", "7.1" or "" */
int  audio_media(void);                                  /* Media Foundation there: music other than WAV can be played */
#endif
