/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - races between computers in the same house: finding games, the lobby, and the post for rollback.c, all over
 * UDP. Nothing is sent twice on purpose: both sides repeat what is the case several times a second, so a lost message
 * does no harm. Only addresses of private networks are answered, everything that arrives is checked before it counts,
 * and no port is open unless a game was opened.
 * Only the search is readable. Everything else is sealed (seal.h): each two computers have keys of their own, and the
 * password, if the game has one, is part of them.
 * In a race everybody knows the addresses of all. When the host falls silent, those who are left tell each other how many
 * decided steps they have; the one with the most becomes the host. Who was away comes back, also with the program
 * started anew (by the name). Two hosts after a broken line: the one with more players stays. See docs/multiplayer.md. */
#ifndef N2_LAN_H
#define N2_LAN_H
#include "race.h"
#include "rollback.h"
#include "version.h"

#define LAN_PORT  52098                  /* and the three after it, for several programs on one computer */
#define LAN_PROTO 6
#define LAN_VERSION (N2_V_MAJOR << 12 | N2_V_MINOR << 6 | N2_V_PATCH)       /* only the same version of the program plays together; 1.0.0 called itself 1 */
#define LAN_NAME  16

enum { LAN_OFF, LAN_LOOKING, LAN_JOINING, LAN_LOBBY, LAN_LOADING, LAN_RACING };

typedef struct {                         /* what the host chooses; as in menu_settings */
    char dir[12], level[12];
    int reverse, weather, laps, opponents, strength, items, damage, nitro, trees, wait, gravity, grip, field;
    int kind, fox, races;                /* 0 ordinary race, 1 fox hunt, 2 death match; the fox: 0 in turn, else seat + 1; races whose points are added up */
    int funny;                           /* the Funny Car of the cheat MACHTHREE may be chosen */
} lan_choice;

typedef struct {
    int here, ready, silent;             /* silent: seconds since the last message */
    char name[LAN_NAME + 2], car[12];
    int paint, gears, pedals;            /* changes gears by hand, brake without reverse */
    int arms[8];                         /* the weapons chosen when choice.items is 2 (item + 1) */
    int missing;                         /* bits: 1 this player lacks the track, 2 << c the car of seat c */
    int loaded;                          /* the number of the race it has loaded */
    race_files files;
} lan_seat;

typedef struct {
    int phase, host, me, boss;           /* me: own seat; boss: the host's */
    int broken;                          /* client in a race: seconds without the host, 0 = all is well */
    int round;                           /* number of the race that is loaded or runs */
    lan_choice choice;
    lan_seat seat[RACE_CARS];
    int done, points[RACE_CARS];         /* races of the series that are over; by seat */
    const char *bad;                     /* why it ended or did not begin: "english|german", NULL = nothing */
    char who[LAN_NAME + 2];              /* whom that concerns */
} lan_state;

#define LAN_WORD  24
typedef struct { char name[LAN_NAME + 2], dir[12], level[12]; int players, racing, locked, sim, proto; } lan_game;

extern lan_state g_lan;                  /* the host may change choice, everybody the own seat */
int lan_look(void);                      /* looks for games; 0 = no network */
int lan_games(lan_game *out, int most);
int lan_open(const char *name, const char *password);    /* opens a game of its own; "" = for everybody in the network */
int lan_join(int game, const char *name, const char *password);
void lan_remove(int seat);               /* host: this computer does not come in again */
void lan_leave(void);
void lan_pump(double now, rollback *r);  /* every picture: reads and writes; now in seconds */
void lan_post(rollback *r);              /* after each roll_tick */
int lan_start(const race_options *o);    /* host: everybody loads this race */
const race_options *lan_race(void);      /* the race to load now (phase LAN_LOADING); seat and wishes are filled in */
void lan_loaded(const char *problem);    /* it was loaded, or not */
void lan_over(void);                     /* host: back to the lobby */
void lan_score(const int points[RACE_CARS]);     /* host: one more race of the series is over */
void lan_yield(void);                    /* host: gives up, the others go on with another host */
extern int lan_cut;                      /* for tests: the line is dead */
#endif
