/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - replay playback (playback.c): the per-frame playback 0x43f8f0 and the
 * four event players it calls, the replay file parser of the viewer start 0x43cd20,
 * and the lap-ghost hand-over 0x43bf40.
 *
 * Replay modes (0x4ba188):
 *   0  race replay in the replay viewer (0x43cd20 -> viewer loop 0x43d570, which calls
 *      the playback frame itself): all cars, the object pools, the camera record and
 *      the four event streams (skids, clouds, objects 'TATS', sounds);
 *   1  race ghost (Ghosts\<track>\<...>Race.rpy, loaded by 0x43c9c0 at race start):
 *      one recorded car shown as car 1, only car states;
 *   2  lap ghost (Ghosts\<track>\<...>Lap.rpy, or the player's best lap recorded in
 *      memory by the recorder and handed over by 0x43bf40): car 1, car states only.
 * In modes 1 and 2 the race loop calls the playback frame (0x421d49) after the
 * recorder while 0x4c01d8 (no ghost) is 0.
 *
 * The playback state, filled by the start routines:
 *   0x4bb670   the whole file in memory (header, then the chunks)
 *   0x4b2fb8   first frame (NIAM data), 0x4c16e8 current frame, 0x4bbd84 its tick
 *   0x4bbd90 / 0x4bbd9c   first / last frame time in ticks (1/15 s)
 *   0x4b3368   playback clock (f64 seconds), 0x4c16e0 its value at the last frame
 *   0x4c01d0   set when the clock reached the last frame
 *   events     pointer, count, cursor:
 *     skids   RUPS 0x4ba18c, 0x4bbd98, 0x4b3348 (80 bytes)
 *     clouds  KLOW 0x4bbd8c, 0x4b3350, 0x4c15dc (40 bytes)
 *     objects TATS 0x4c01e0, 0x4bb59c           (32 bytes)
 *     sounds  !DNS 0x4bbdc0, 0x4b334c           (24 / 12 bytes)
 *     camera shots STUC 0x4b3380, 0x4bbd78 (64 bytes in the file, 0x88 in memory at
 *     0x4bbdc8 + 0x88 * i, read by the viewer)
 *
 * Calls of the game's sound library go through n2_fx (physics.h) with the original's
 * arguments (all stdcall in the game):
 *   0x452580 (sid, 0, 2) -> voice      start a one-shot sound
 *   0x452540 (sid, 1, 2, 1.0f) -> voice   start a looped sound
 *   0x452b70 (voice, x, y, z, 0, 0, 0)  position
 *   0x452800 (voice, vol) / 0x4527b0 (voice, range)   volume / range
 *   0x452760 (voice)                    stop
 * the loaders' file, heap and presentation calls:
 *   0x41e1c0 (path) -> handle (u32 +0xc = size) or 0   game file open (stdcall)
 *   0x41e590 (buf, size, handle) -> bytes read / 0x41e6d0 (handle)   read / close
 *   0x44a8f0 (size) -> block or 0 / 0x44a910 (block)   heap
 *   0x451330 (), 0x450380 (1), 0x451ac0 ()             viewer set-up before the level
 *   0x4680fc (path, find_data) -> handle or -1 / 0x468104 (handle)   FindFirstFileA /
 *            FindClose; the size is read from find_data + 0x20
 *   0x45c250 (path, "rb" 0x46b924) / 0x45c0e0 (buf, 1, size, fp) / 0x45c060 (fp)   CRT
 *   0x424c50 (1)                                       car record of driver 1
 * and the per-race car constants 0x4253c0 (car index) when a car's scale +0x90
 * changes (the shrink item): ported in Python (tools/cars.py), the C build calls the
 * game's routine. CRT log (0x45ca04) / fmod (0x45c3c0) / sqrt: the game's in the hook
 * build, the 64-bit ucrt's in the test build (as the rest of the port).
 */
#ifndef N2_PLAYBACK_H
#define N2_PLAYBACK_H
#include "physics.h"

/* 0x43f8f0: one playback frame. Clamps the clock to the replay, seeks the frame at
 * or before the clock's tick, decodes it and the next one into the two snapshot sets
 * and writes the blend of the two into the cars (car c, or car c + 1 for a ghost);
 * in a race replay also into the object pools and the camera, then runs the event
 * players. Remembers the clock in 0x4c16e0. */
N2_API void __cdecl n2_playback_frame(void);

/* 0x4412c0: the 128 newest skid quads up to the clock into the skid table 0x4a1450 */
N2_API void __cdecl n2_playback_skids(void);
/* 0x4413b0: the live clouds at the clock into the cloud pool 0x49cc50 */
N2_API void __cdecl n2_playback_clouds(void);
/* 0x441610: the object events up to the clock rebuild the tables 0x4c3998 / 0x4c3198 */
N2_API void __cdecl n2_playback_objects(void);
/* 0x4410c0: the sound events between the last and the current clock, then the
 * looped channels 0x4bb5b0 */
N2_API void __cdecl n2_playback_sounds(void);

/* 0x43cdef..0x43d26b (inside the viewer start 0x43cd20, after the file was read to
 * 0x4bb670 and 0x4bbd88 set): header counts, drivers into the driver table 0x4c5b2c,
 * the chunk walk, the frame range and the camera shots. `size` is the file size. */
N2_API void __cdecl n2_playback_parse(uint32_t size);

/* 0x43d32d..0x43d360: the state the viewer start sets before its loop (first frame,
 * cursors and clocks zero) */
N2_API void __cdecl n2_playback_reset(void);

/* 0x43bf40: end of a lap in a lap-ghost race (mode 2): when the lap was the best
 * (0x4ab8ec == 1) or there is no ghost yet (0x4c01d8), the lap recorded in memory
 * becomes the ghost (copied to 0x4bb670, car 0 copied to car 1); then the recorder
 * and playback restart at clock 0. */
N2_API void __cdecl n2_playback_lap_ghost(void);

/* 0x43cd20 up to its level load: reads the replay `path` (guest address of a C
 * string) into one heap block, replay mode 0, `kind` to 0x4bbd88 (0 menu replay,
 * 1 attract / benchmark, 2 keeps driver 0's paint), parses it (n2_playback_parse),
 * runs the viewer's set-up calls and copies the level name to 0x4bbda0. Returns 0 on
 * failure (as the original); on 1 the caller loads the level 0x42ec60(file + 0x18 track,
 * file + 0x28 level), then calls n2_playback_reset and runs the viewer. */
N2_API int __cdecl n2_playback_open(uint32_t path, int32_t kind);

/* 0x43c9c0(path): the ghost loader at race start (modes 1 / 2). Car 1 / driver 1 start
 * as copies of car 0 / driver 0; the file is read with FindFirstFile + fopen / fread
 * into a block of max(size, 512 KiB). Missing or short file, not exactly one driver or
 * another game mode (header u16 +0x42 vs 0x4ab894) set 0x4c01d8 and return 0. Else
 * driver 1 takes the file's driver, car record 1 is built, the car count becomes 1 and
 * playback starts at the file's frame 0; returns 1. `find_data` is a WIN32_FIND_DATAA
 * sized scratch buffer (guest address) for the FindFirstFileA call. */
N2_API int __cdecl n2_playback_load_ghost(uint32_t path, uint32_t find_data);

/* 0x43f526..0x43f58d: the viewer's shot type 7 (game camera): the replay's own camera
 * 0x46de30 (when its view mode is not negative) into the render camera 0x485770..,
 * view mode 0x4990c0, field of view = screen width 0x4e1a94 / 10, 0x4c01dc = 1.
 * The viewer's other seven shot types (0x43e457..0x43f526, with the look-at 0x43d420
 * and mouse free camera) are not ported. */
N2_API void __cdecl n2_playback_game_camera(void);

#endif
