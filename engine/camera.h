/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - the in-race camera (camera.c): the part of the race loop 0x41e710
 * from 0x421164 to 0x421982, which places the camera on the camera car once a
 * frame after the cars' physics (it is inline code in the original, not a
 * function).
 *
 * The block uses some of the race function's stack locals. They are passed as
 * n2_cam_loc: s[k] is the dword at [esp + 4k] of the race function (frame esp,
 * nothing pushed). Read: 0x5c (mouse look on). Written: 0x14..0x38 (except
 * 0x30) and the rotations 0x68..0x88 and 0xe4..0x104; none of the written ones
 * is read again before being overwritten (neither later in the frame nor in the next frame),
 * so only 0x5c is a real input. 0xe4..0x104 is a second matrix (product of the
 * view offset 0x4d82c0), also written and dead afterwards.
 *
 * Precondition: the caller has checked the network / attract-camera branch
 * (0x42041f: 0x4d465c && 0x4da410 && 0x4c5b00 all non-zero), which is not
 * ported; n2_camera_frame is the other branch. N2_CAM_NETWORK() tests it.
 *
 * Mouse: the DirectInput mouse read of 0x4492c0 goes through n2_fx (physics.h):
 *   n2_fx(N2_FX_MOUSE_STATE, 2, {16, buf}): IDirectInputDevice::GetDeviceState
 *       of the mouse device (*0x4d4acc) into the 16-byte DIMOUSESTATE at engine
 *       address buf; returns the HRESULT;
 *   n2_fx(N2_FX_MOUSE_ACQUIRE, 0, NULL): its Acquire, made when the state call
 *       returned 0x8007001e (input lost); the poll then changes nothing else.
 * The ids are the addresses of the two device calls inside 0x4492c0. buf is a
 * zeroed local (the original leaves an uninitialised one; on other failure
 * codes it goes on with whatever is in it).
 */
#ifndef N2_CAMERA_H
#define N2_CAMERA_H
#include "physics.h"

#define N2_FX_MOUSE_STATE   0x4492d2u
#define N2_FX_MOUSE_ACQUIRE 0x4492e4u

#define N2_CAM_NETWORK() (n2_u32(0x4d465cu) && n2_u32(0x4da410u) && n2_u32(0x4c5b00u))

typedef struct { uint32_t s[0x110 / 4]; } n2_cam_loc;

/* 0x421164..0x421982: mouse poll (0x4492c0), the camera of view mode 0x4990c0
 * (0 and 2 fixed to the body, 2 tilted by the body's +0x78 / +0x80, 1 chase;
 * other values keep last frame's camera), the
 * view offset of 0x4d82c0 and the rear-view mirror camera (option 0x10). */
N2_API void __cdecl n2_camera_frame(n2_cam_loc *L);

/* 0x4492c0 on its own: the mouse poll and its bookkeeping (deltas 0x4d4adc /
 * 0x4d4ad8, cursor 0x4d4f58 / 0x4d4f54 clamped to 0x4e1a94 x 0x4e1ca4, buttons
 * 0x4d4f5c and the changed buttons 0x4d82b4). */
N2_API void __cdecl n2_mouse_poll(void);

#endif
