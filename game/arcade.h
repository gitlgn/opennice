/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - open reimplementation of N.I.C.E. 2
 * The arcade game of n2_arc: four levels of races, points, new cars for good places (docs/menus.md section 2).
 * One running game and the Hall of Fame, kept in one file beside the program. */
#ifndef N2_ARCADE_H
#define N2_ARCADE_H

typedef struct { int points, standing, grid; char name[20]; } arcade_driver;             /* driver 0 is the player; standing and grid from 1 */
typedef struct { char dir[24], level[24]; int weather, done; } arcade_race;
typedef struct { char car[32]; int klass, need, open; } arcade_car;                      /* need: races among the first three */
typedef struct { char name[20]; int score; } arcade_score;
typedef struct {
    int on, per, next, kind, tops, level, score;         /* per: races in a level; next: how many are driven; kind: 0 all the same car, 1 cars of one class */
    int nplan, ncars;
    char name[20];
    arcade_driver driver[8];
    arcade_race plan[96];
    arcade_car car[64];                                  /* in the order in which they are won */
} arcade_game;
extern arcade_game g_arc;
extern arcade_score g_fame[10];
extern arcade_driver g_table_after[8];                   /* as the last race left it, before a new level starts at zero */

enum { ARCADE_UP = 1 /* next level */, ARCADE_OVER = 2, ARCADE_WON = 4 };
void arcade_keep(void);                  /* writes the file, e.g. after the name was changed */
void arcade_load(const char *file, const char *game_dir);
const char *arcade_new(void);                            /* with g_arc.name, per and kind; a problem or NULL */
void arcade_extra(void);                                 /* the demo's own cars join the game, also a running one */
int  arcade_open(int race[3]);                           /* the next three that can be chosen */
int  arcade_strength(int wish);                          /* the opponents' least strength grows with the level */
void arcade_field(int car, int paint, int cars[8], int paints[8]);       /* all as numbers in g_cars; [0] is the player */
/* a race is over: place from 1. What happened; new cars as numbers in g_arc.car */
int  arcade_done(int race, const int place[8], const char *const name[8], int *fresh, int *nfresh);
#endif
