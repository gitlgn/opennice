/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - open reimplementation of N.I.C.E. 2
 * The three cars of N.I.C.E. 1 (Impala, Mustang, Hellcat) as N.I.C.E. 2 cars: folders Autos\N1Impala, N1Mustang and
 * N1Hellcat, turned into N2's files while they are read out of the player's own N1 folder (n1_dir() in n1track.h);
 * nothing of them is stored or shipped. Values and measures: docs/formats.md, "N1 cars on N2 physics". */
#pragma once
#include "data.h"
int n1_cars(void);                                       /* how many there are: 0 without the N1 folder */
const char *n1_car(int i);                               /* folder name below Autos */
int n1_is_car(const char *path);                         /* a path below Autos\<one of them> */
uint8_t *n1_car_file(const char *path, size_t *size);    /* NULL = not there */
