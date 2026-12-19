/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - the replay recorder (recorder.c): the per-frame recording 0x43a260
 * and the two sound events 0x43b610 / 0x43b6b0.
 *
 * cdecl with the original's arguments. They only write the recorder's state and
 * its buffers; the buffers go to the replay part files through the game's CRT
 * fwrite 0x45c270, called through n2_fx (physics.h) with the original's arguments.
 * See recorder.c for the layout of the recording state.
 */
#ifndef N2_RECORDER_H
#define N2_RECORDER_H
#include "physics.h"

/* 0x43a260: called once a frame by the race loop (0x421ced), except while an
 * in-memory lap recording (0x4ba188 == 2) has no ghost car (0x4ab8e0 == 0), where
 * the loop clears the recording clock 0x4b3378 instead. Takes the current state of
 * the cars (and, in a race recording, the object pools and the camera), adds the
 * frame dt to the recording clock and writes one interpolated frame for every
 * 1/15 s tick the clock passed; then flushes full buffers to their files. */
N2_API void __cdecl n2_record_frame(void);

/* 0x43b610: one-shot positional sound `sid` at x, y, z with volume `vol` and
 * pitch `pitch` (event type 0, 24 bytes). */
N2_API void __cdecl n2_record_sound(int sid, float x, float y, float z, float vol, float pitch);

/* 0x43b6b0: sound channel event (type 1, 12 bytes): looped sound `sid` started on
 * channel `ch` by car `owner` (sid -1: the channel was stopped). */
N2_API void __cdecl n2_record_channel(int sid, int ch, int owner);

#endif
