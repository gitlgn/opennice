/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - the controllers XInput knows by number (0 to 3): what they are called, and which one was chosen to drive. */
#pragma once
extern int g_pads;                                       /* the ones that are there, a bit each */
void pad_found(int slot);                                /* it is there now: ask what it is */
const char *pad_name(int slot);                          /* short, for the menu: "8BitDo Ultimate 2C", "Xbox 360" */
int pad_chosen(void);                                    /* the number of the one chosen; -1 = automatic, or it is not there */
int pad_next(int from, int dir);                         /* the setting's next value among those that are there (0 = automatic, else number + 1); from = there is none */
void pad_choose(int setting);                            /* remembers the device, too: numbers change with the order of plugging in */
