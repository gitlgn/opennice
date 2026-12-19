/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - a live race: the engine (engine/) on memory of its own, fed with the player's
 * controls and recorded frame by frame. What the drawing sees is an ordinary n2d_replay that
 * grows while the race runs; it knows nothing of the engine, and the engine nothing of it. */
#ifndef N2_LIVE_RACE_H
#define N2_LIVE_RACE_H
#include "data.h"
#include <stddef.h>

#define RACE_RATE 60                     /* steps and frames per second */
#define RACE_CARS 8

typedef struct {
    char track[12], level[12];
    int weather, laps, strength, damage, items, ncars;
    int people, seat;                    /* race between computers: a bit for each car driven by hand (0 = only car 0), the car of this computer */
    int gears_by_hand[RACE_CARS], pedals_apart[RACE_CARS];       /* with people: wishes of each */
    int autopilot;                       /* no player: the computer drives car 0 as well */
    int manual_gears, sound, word;       /* word: option bits for tools/native_check.py (autopilot 2) */
    int reversed, mirrored, nitro, trees, realistic, alone, pedals;        /* trees: solid; alone: the opponents do not wait; pedals: no reverse gear with the brake */
    int endless;                         /* training: laps without end, no damage (the original's mode 1) */
    int spring, gears, tyres;            /* set-up of car 0: -2 soft .. 2 hard, -2 short .. 2 long; tyres 0 for the weather, 1 dry, 2 wet */
    int gravity, grip;                   /* percent; 0 = the original's 180 and 100 */
    int n1plain;                         /* N.I.C.E. 1's tracks without the help over jumps and through loops */
    int n1arms_off;                      /* without N.I.C.E. 1's ball bearings and crash barrier deflector (n1arms.c) */
    int death;                           /* death match (the original's mode 4): no laps, the last one who still drives wins */
    int hunt;                            /* fox hunting (the original's mode 5): who starts first is the fox, the others 15 s later */
    char name[8][18];                    /* "" = the original's choice */
    int armed;                           /* weapons: load says who has which */
    short load[8][22];                   /* ammunition of each item, -1 = not there */
    int part[5], wear[12];               /* car 0: levels 0 .. 5 of engine, tyres, brakes, suspension, body (driver +0x4a + 2k); damage in percent as race_damage counts it */
    unsigned seed;
    n2d_driver car[RACE_CARS];           /* 0 = the player */
    int grid[RACE_CARS];                 /* starting place, 1 = front */
} race_options;

enum { RACE_GEAR_UP = 1, RACE_GEAR_DOWN = 2, RACE_HANDBRAKE = 4, RACE_LAUNCH = 8, RACE_FIRE = 0x10, RACE_NEXT_ITEM = 0x20,
       RACE_LAST_ITEM = 0x40, RACE_RESET = 0x100, RACE_HORN = 0x200 };       /* LAUNCH: the nitro booster while held */
typedef struct { int keys; float steer, pedal; } race_input;     /* steer -1 left .. 1 right, pedal -1 brake .. 1 throttle */

typedef struct {
    int place, lap, finished, rank;      /* lap: 0 before the start line; rank: order of finishing, 1 = winner */
    float lap_time, last_lap, best_lap, total, speed, rpm, rpm_max;       /* seconds, km/h */
    float heat;                          /* of the engine: above 0.8 it suffers */
    int gear, wrecked;                   /* -1 reverse, 0 neutral */
    char name[20];
} race_standing;

const char *race_start(const char *game_dir, const race_options *o, n2d_replay *rec);   /* NULL or what went wrong */
int race_step(const race_input *in);     /* one step of 1 / RACE_RATE s; 0 when the race is over or broke off */
/* For the functions below and the recording, car 0 is always the one of this computer: it changes places with car 0.
 * Races between computers: all compute the same race from the same options and the same inputs. Kept states and check
 * sums leave out nothing that the race depends on. */
#define RACE_AXIS 127
typedef struct { unsigned short keys; signed char steer, pedal; } race_hand;     /* an input as it travels */
typedef struct race_kept race_kept;
race_hand race_to_hand(const race_input *in);
int race_step_all(const race_hand in[RACE_CARS], int people);      /* people: who drives by hand from this step on */
race_kept *race_keep(race_kept *into);   /* the race as it is now; NULL makes a new one. NULL = not enough memory */
void race_back(const race_kept *k);      /* goes on from there */
void race_forget(race_kept *k);
size_t race_kept_size(const race_kept *k);
unsigned race_sum(int all);              /* check sum; all: also what only concerns this computer's picture and sound */
#define RACE_SIM 1                       /* the race's arithmetic: one more with every change of engine/ that a race can feel */
typedef struct { unsigned program, track, types, car[RACE_CARS]; } race_files;      /* check sums of what was loaded for the race */
void race_loaded(race_files *out);
void race_heard(int step);               /* before steps are computed again: sounds up to this step are settled */
void race_mute(int on);                  /* steps that are made up for are not heard */
void race_listen(void);                  /* after it: the sounds that go on, once a tick */
void race_watch(int car);                /* whose sounds and messages */
void race_quiet(void);                   /* the race is over: the cars' lasting sounds end (items that hum, tyres) */
int race_people_left(void);              /* persons who still race: neither through nor out */
int race_people(void);                   /* who still drives by hand */
void race_eye(int seat, int car, float *height, float *forward);   /* where the camera on the bonnet sits */
/* sign for the next curve, like the original's: 0 none, 1..3 wider to tighter, 4 turn round or hairpin, 5 bends, 6 fork, 7 narrow;
 * negative = to the left. over: km/h above what the curves ahead allow */
int race_arrow(int car, float *over);
/* weapons: slot[0] the chosen one, [1] and [2] others at work, -1 none; left: what is left of the chosen one, 0 .. 1 */
int race_items(int car, int slot[3], float *left, int *active);      /* 0 = a race without weapons */
int race_aim(float *pos);                /* 2: the place aimed at is in pos, 1: straight ahead, 0: nothing to aim */
/* what the player's hands feel after the last step, 0 .. 1: heavy = blows and rough ground, fine = sliding tyres and small bumps */
void race_shake(float *heavy, float *fine);
float race_damage(int car, int part);     /* 0 .. 1; parts see menu_damage */
float race_n1_retry(int car);            /* N.I.C.E. 1 tracks: seconds left for "Let's try again!" after being put back */
int race_flat(int car);                  /* burst tyres: 1 left side, 2 right side */
int race_ammo(int item);                 /* what the player has left */
int race_out(int car);                   /* through or out of the race */
int race_message(char *out, int size);   /* what the original tells the player now; 0 = nothing */
void race_stand(int car, race_standing *out);

void race_crickets(const char *track, float loud, double dt);        /* dusk and night; NULL = quiet */
void race_boost(int on, double dt);       /* the sound of the nitro booster, once a frame while racing */
/* sound: the race's steps make it themselves; a recording is played with race_hear after race_stage */
void race_volumes(int own, int others, int track, int speaker);      /* 0 .. 100, announcements on or off */
void race_ears(const float *pos, const float *right, const float *up, const float *fwd);
const char *race_stage(const char *game_dir, const n2d_replay *r);   /* engine, track and cars for a recording from a file */
void race_hear(const n2d_replay *r, double frame, int car, int inside, float dt);     /* inside: the camera travels with the car */

float race_safe(void);                   /* death match: seconds until weapons work */
float race_survived(int car);            /* death match: seconds until it was out */
int race_hunt(float *lost, float *wait);  /* the fox, -1 = another race; lost: seconds without the lead, 30 = caught; wait: until the hunters start */
float race_clock_left(void);             /* > 0: seconds until the start */
void race_tune(int spring, int gears, int tyres);        /* changes it while the race runs */
int race_in_pit(void);                   /* the player stands at the pit */
/* both read the player's own files; not while a race is on */
int race_power(const char *dir, const char *code, int *power);       /* what the arcade game sorts the cars by; 0 = no such car */
void race_fame(const char *dir, int i, char *name, int size, int *score);       /* the original's ten best */
int race_adapt(int strength);            /* after the race: what the opponents need next time, as in the original */
int race_over(void);                     /* the player (or everybody) has finished */
/* the cheat BUGGYBOY's keys (0x41f4e1): repair the car in view, the computer drives (again) or not, opponents' strength
 * +1 / -1 %. -1 = not now (no race, or one of several computers); else 1, the autopilot on (1) or off, the new strength */
enum { RACE_CHEAT_REPAIR, RACE_CHEAT_PILOT, RACE_CHEAT_HARDER, RACE_CHEAT_EASIER };
int race_cheat(int what);
const char *race_error(void);
const char *race_check_program(const char *dir);         /* NULL or "English|Deutsch": why the game cannot race */
int race_dump(const char *file);         /* the engine's memory, for tools/native_check.py */
#endif
