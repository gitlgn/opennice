/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - open reimplementation of N.I.C.E. 2
 * Two weapons of N.I.C.E. 1 that N.I.C.E. 2 lacks, an own addition in game/ (the engine stays as it is): ball bearings
 * (dropped behind, the cars over them slide) and the crash barrier deflector (a hit on the side glances off, five to ten
 * times). Their state lies in the engine's memory (N2_OWN), so going back over the LAN stays right. docs/status.md. */
#pragma once

#define N1_BALLS_SLOT 22                 /* the slot the display shows for the ball bearings */

void n1arms_start(int ncars, int on, unsigned seed);         /* at the start of a race; on: weapons and the switch */
void n1arms_input(int c, int *keys, int *changed);           /* the player's keys of car c before the engine sees them */
void n1arms_before(void);                                    /* before a step of the engine */
void n1arms_after(float dt);                                 /* after it */
int n1arms_balls(int c);                                     /* loads left; -1 = none in this race */
int n1arms_chosen(int c);                                    /* 1 = the ball bearings are the chosen weapon */
int n1arms_deflector(int c);                                 /* hits left */
int n1arms_patch(int i, float pos[3], float way[2], float *size);          /* the ball bearings on the road, i = 0 .. N1_PATCHES - 1 */
#define N1_PATCHES 24
