/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - Eddi's remarks and the list of all clips (docs/career.md, "Clips"). */
#ifndef N2_FILMS_H
#define N2_FILMS_H

extern int g_films_quiet;                                /* checks: nothing comes by itself */
extern char g_film_tip[160];                             /* stands below Eddi while he gives it */
/* remarks outside the original's places; only with the setting "everywhere" */
void eddi_say(const char *clip);                         /* file name without folder and ending, several with "|": one of them by lot */
void eddi_once(int what, const char *clip);              /* the same, once per start of the program and number 0 .. 31 */
void eddi_group(const char *group);                      /* one of a group of EddiDB */
void eddi_place(int place, int out);                     /* after a race outside the career */
void eddi_hello(int days);                               /* since the program was used last */
void eddi_track(const char *level);                      /* about the country, once per start */
void eddi_idle(double seconds);                          /* nobody has touched anything in the menus for so long */
void eddi_tip(void);
/* the player of all clips */
enum { FILM_GROUPS = 11 /* the last three: N.I.C.E. 1 */ };
typedef struct { char path[64], title[56], text[200]; int group; } film_info;
int  film_list(const film_info **out);                   /* of all groups, sorted */
const char *film_group(int group);

#endif
