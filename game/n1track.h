/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - open reimplementation of N.I.C.E. 2
 * The tracks of N.I.C.E. 1 (1997), turned into N.I.C.E. 2's files while they are read, out of the player's own N1 folder;
 * nothing of them is stored or shipped. Formats: docs/formats.md, "N.I.C.E. 1". */
#pragma once
#include "data.h"
void n1_set_dir(const char *dir);                        /* "" = look for the game of GOG.com */
const char *n1_dir(void);                                /* "" = none found */
int n1_is_track(const char *path);                       /* a path below one of the N1 track folders */
uint8_t *n1_file(const char *path, size_t *size);        /* NULL = not there */
int n1_level(int i, char dir[24], char level[24], char title[64]);       /* i = 0..11, for the menus; 0 = no N1 folder */
