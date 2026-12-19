/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - plays the original's clips: AVI files with Cinepak pictures and plain PCM sound, one at a time; also the
 * FLI animations of N.I.C.E. 1 and a still picture (.TGA), shown for some seconds. */
#ifndef N2_VIDEO_H
#define N2_VIDEO_H

int  video_open(const char *path);                       /* starts it; 0 = not there or not readable */
void video_close(void);
int  video_step(double dt);                              /* once a frame; 1 while it runs */
int  video_picture(float *w, float *h);                  /* texture id or -1; the part of it that is filled, 0 .. 1 */
void video_size(int *w, int *h);
int  video_check(const char *path, int *frames, int *bad);             /* for checks: decodes all frames, no picture, no sound */

#endif
