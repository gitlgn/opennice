/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - open reimplementation of N.I.C.E. 2
 * Best lap times: one per track, direction and car, kept in a text file beside the program. */
#ifndef N2_RECORD_H
#define N2_RECORD_H
typedef struct { char level[24], car[32], day[12]; int back, weather, ms; } lap_record;    /* day: yyyy-mm-dd; back: 1 reversed, 2 mirrored, 3 both */
void record_load(const char *file);
/* 0: the old time was better, 1: best of this car, 2: best of the track; saved at once */
int record_add(const char *level, int back, const char *car, int ms, int weather);
int record_list(const char *level, int back, const lap_record **out, int most);        /* best first */
int record_best(const char *level, int back);            /* ms or 0 */
#endif
