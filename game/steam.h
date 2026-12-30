/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - where Steam has installed something: read from Steam's own files, in all its libraries. */
#ifndef N2_STEAM_H
#define N2_STEAM_H
#include <stddef.h>

enum { STEAM_NICE2 = 853330, STEAM_NICE1 = 844940, STEAM_MUSIC2 = 1286440, STEAM_MUSIC1 = 1285980 };   /* Steam's numbers */

/* The folder of an app, kind = "common" (games) or "music"; n = 0, 1, ...: one per library that lists it. 0 = no more. */
int steam_folder(int app, const char *kind, int n, char *out, size_t size);
#endif
