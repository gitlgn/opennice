/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - the race frame's sound logic (sound.c):
 *
 *   n2_car_sounds    race loop 0x4201a4..0x42041f (inline code, before the
 *                    camera): the camera car's one-shot announcements and the
 *                    acceleration-time stats of the debug overlay;
 *   n2_ambient_frame 0x442130 (called at 0x422cff at the frame's end): the
 *                    listener, every car's engine / skid / wind channels and the
 *                    track's ambient sounds (road-range zones and point sounds).
 *
 * The sound library is not ported. Its calls go through n2_fx(addr, n, args)
 * (physics.h) with the address of the called function and the original's
 * arguments (floats as raw bits); all of them are stdcall in the original.
 *
 *  addr      args                       what it does / what the port uses
 *  0x452540  sound, loop, mode, vol     start a sample on a free channel (0x452580)
 *                                       and set its volume; returns the channel
 *                                       or -1 (sound off, no free channel, no
 *                                       buffer). USED: stored (car +0x734,
 *                                       0x4c16f4) / sign tested (car-sound flag).
 *  0x452580  sound, loop, mode          start a sample on a free channel; returns
 *                                       the channel (0..15) or -1. USED: stored
 *                                       (car +0x738, zone +0x10 / +0x12 as i16,
 *                                       point +0x1a as i16) and sign-tested
 *                                       (zones: 16-bit, others: 32-bit).
 *  0x452760  ch                         stop the channel and free it
 *  0x4527b0  ch, dist                   channel distance parameter (+0x80)
 *  0x452800  ch, vol                    channel volume (0..1)
 *  0x452890  ch, pan                    channel pan (-1..1)
 *  0x452900  ch, ratio                  channel frequency ratio (1 = the sample's)
 *  0x4529a0  ch, mode                   3D mode: 2 positional, else head-relative
 *  0x452a20  x, y, z, rot*, vx, vy, vz  listener position / matrix / velocity
 *  0x452b70  ch, x, y, z, vx, vy, vz    channel position / velocity
 *  0x452c90  -                          per-frame update of all channels
 *  0x4522f0  on                         the software mixer's echo flag 0x52adb8
 *                                       (on: clears the two delay lines)
 *  0x44c000  -                          network cars' channels (0x4d9118 table),
 *                                       only while 0x4c5b00 is set
 * Only 0x452540 / 0x452580 return a value that the routines use. The channel
 * numbers depend on the device (whether a sample is still playing decides which
 * channel is free; with sound off or a failed buffer they are -1); they only
 * steer later sound-library calls and the channel fields, never the random
 * draws or any game state. The test build returns logged / fuzzed values.
 *
 * Game state the routines read and write besides the channel fields:
 *   n2_car_sounds: car +0x4e4 / +0x4e8 (time in first / last place, sound
 *   only), 0x4ab860 / 0x4ab828 / 0x4ab830 (time above 0.3, time when 27.8 / 55.6
 *   was reached; read only by the debug overlay 0x422467), race locals 0x14 /
 *   0x18 (dead) and 0x38 (camera car record), 0xac (start sound played; only
 *   read here). The option test 0x448070(0x400000, 0) is inline (a pure read of
 *   0x4d3e3c).
 *   n2_ambient_frame: the zone timers and the list 0x4c3108 of the zones /
 *   points heard (i16, -1 terminated, read only by the debug overlay
 *   0x422569); draws from the race's generator (n2_rand, 0x4481a0) for
 *   one-shot zone sounds: those draws follow from the road point, dt, the
 *   tables and 0x46f5dc alone.
 *
 * Ambient tables (filled by the level's sound loader 0x430600.. from
 * Sounds.txt and <level>.SND, only with sound on 0x46f5dc and option 0x8000):
 *   0x4c2500 + 0x30 * d  sound definitions (count 0x4c16fc, Sounds.txt):
 *       +0 i16, +2 i16 looped (0 = one-shot at random intervals), +4 i16,
 *       +8 f32 volume (x 0.01), +0xc / +0xe i16 repeat interval min / max
 *       (tenths of a second), +0x10 / +0x12 i16 first delay min / max,
 *       +0x14 name, +0x2c i16 sample handle (0x452460)
 *   0x4c1f00 + 0x18 * k  road-range zones (count 0x4c16f0 <= 64; .SND ranges):
 *       +0 / +2 i16 first / last road point, +4 i16 definition, +6 i16 sample
 *       handle (-1: echo zone), +8 f32 one-shot timer, +0xc f32 loop fade-in,
 *       +0x10 / +0x12 i16 the loop's two channels, +0x14 i16 active
 *   0x4c1700 + 0x20 * k  point sounds (count 0x4c3104 <= 64; .SND points):
 *       +0..+8 f32 position, +0xc f32 volume, +0x10 f32 radius (x 0.1),
 *       +0x14 i16 sample handle, +0x16 i16 (file +0x10), +0x18 i16 definition,
 *       +0x1a i16 channel, +0x1c / +0x1e i16 first / last road point heard
 *       (road points around the nearest within volume x radius)
 *   f32 0x4c16f8 / 0x4c3100 / 0x4c3188: own-car / other-car / ambient volume.
 */
#ifndef N2_SOUND_H
#define N2_SOUND_H
#include "camera.h"              /* n2_cam_loc, physics.h */

/* 0x4201a4..0x42041f. Writes s[0x38/4] (camera car record) and maybe s[0xac/4],
 * s[0x14/4], s[0x18/4]. Afterwards the original has ebx = camera car record,
 * ebp = its body (+0xa8), esi = 0, edi = 1. */
N2_API void __cdecl n2_car_sounds(n2_cam_loc *L);

/* 0x442130(road_point): road_point is the race local 0x18 (camera car's road
 * point +0xec, stored at 0x42198c). */
N2_API void __cdecl n2_ambient_frame(uint32_t road_point);

#endif
