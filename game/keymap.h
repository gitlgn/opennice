/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - which keys and which gamepad inputs drive the car. Keyboard and gamepad are set apart from each other;
 * every action has up to two of each. Kept in the settings file as keys_<action> and pad_<action>. */
#ifndef N2_KEYMAP_H
#define N2_KEYMAP_H
#include <stdio.h>

enum { CTL_LEFT, CTL_RIGHT, CTL_GAS, CTL_BRAKE, CTL_HANDBRAKE, CTL_GEARUP, CTL_GEARDOWN, CTL_NITRO, CTL_FIRE, CTL_NEXT, CTL_LAST,
       CTL_RESET, CTL_HORN, CTL_VIEW, CTLS };
enum { BIND_KEYS, BIND_PAD };
/* gamepad inputs: 1 .. 16 = bit + 1 of XINPUT_GAMEPAD.wButtons, then triggers and the directions of the sticks */
enum { PAD_LT = 17, PAD_RT, PAD_LX_LEFT, PAD_LX_RIGHT, PAD_LY_DOWN, PAD_LY_UP, PAD_RX_LEFT, PAD_RX_RIGHT, PAD_RY_DOWN, PAD_RY_UP, PAD_INPUTS };

extern unsigned char g_bind[2][CTLS][2];                 /* virtual key or gamepad input; 0 = none */

const char *bind_action(int what, int german);           /* "Steer left" */
const char *bind_text(int dev, int what, int german);    /* "Left, A"; a static buffer */
const char *bind_input(int dev, int code, int german);   /* the name of one key or input */
int  bind_allowed(int dev, int code);                    /* 0: kept for something else (Esc, F2 .. F12, Start, ...) */
int  bind_set(int dev, int what, int code);              /* the new one first, the old first second; returns the action that lost it, or -1 */
int  bind_has(int dev, int what, int code);
void bind_default(int dev);
float bind_pad(const void *gamepad, int code);           /* XINPUT_GAMEPAD: 0 .. 1, sticks without their dead zone */
int  bind_analog(int code);                              /* a trigger or a stick */
int  bind_put(const char *name, int n);                  /* from the settings file; 0 = no such name */
void bind_save(FILE *f);
#endif
