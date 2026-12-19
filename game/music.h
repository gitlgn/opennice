/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - music in the race. The original played the CD in the drive; here: the soundtracks of N.I.C.E. 2 (the game's
 * Music folder, else the Steam soundtrack) and N.I.C.E. 1 (Steam soundtrack), and a folder of the player's own choice.
 * Without any of them there is no music. */
#ifndef N2_MUSIC_H
#define N2_MUSIC_H

enum { MUSIC_N2, MUSIC_N1, MUSIC_OWN, MUSIC_SOURCES };
typedef struct { char path[260], name[64]; int source, index; } music_title;    /* index within its source */

extern char g_music_dir[260];                            /* the player's own folder, "" = none; kept in the settings file */
int  music_find(const char *game_dir);                   /* looks again; returns how many titles */
int  music_titles(const music_title **t);
const char *music_where(int source);                     /* the folder found, "" = none */
int  music_on(const music_title *t);                     /* chosen in the menu */
void music_play(void);                                   /* the chosen ones to audio_music */
#endif
