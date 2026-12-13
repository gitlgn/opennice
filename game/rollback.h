/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - a race that several computers compute together. Only inputs travel; the host decides which input counts
 * for which step. Everybody keeps the race after the last decided step ("sure") and computes from there to the present
 * with guesses for what is not known yet: the others go on doing what they did last. So the own car reacts at once,
 * nobody waits for anybody, and all end with the same race. See docs/multiplayer.md.
 * Everybody remembers all decided inputs. Who was away for long, or has started the program anew, gets them and computes
 * the race again from the start, a minute in less than a second; so no state of the engine ever travels, and everybody
 * can become the host.
 * Knows nothing of networks: messages are written and read as blocks of bytes. */
#ifndef N2_ROLLBACK_H
#define N2_ROLLBACK_H
#include "race.h"

#define ROLL_RATE    60                  /* a check sum every so many steps */
#define ROLL_MESSAGE 1200                /* no message is longer */
typedef struct rollback rollback;

typedef struct {
    int now, sure;                       /* steps: the present, the last decided one */
    int people;                          /* who drives by hand, a bit each */
    int again;                           /* steps computed in the last tick */
    int behind;                          /* client: steps between the own present and the host's, as far as known */
    int silent;                          /* steps since the last message (host: the longest) */
    int apart;                           /* bits: computers that computed something else */
    int back;                            /* client: 0 = in the race, else percent of the way back into it */
    int again_all;                       /* so often the whole race was computed again */
} roll_state;

/* after race_start with o->people; host: seat 0. wait: steps the host waits for an input before it decides without it */
rollback *roll_open(int host, int seat, int people, int wait);
void roll_close(rollback *r);
int roll_tick(rollback *r, const race_input *in);        /* one step of time; afterwards the engine is at the present. 0 = broke off */
int roll_write(rollback *r, int to, unsigned char *out);         /* the message for this seat (clients: 0), its size */
int roll_read(rollback *r, int from, const unsigned char *in, int size);  /* 0 = refused, nothing of it counts */
int roll_history(rollback *r, int to, unsigned char *out);       /* host, after roll_write until it gives 0: steps for somebody far behind */
void roll_return(rollback *r, int seat);                 /* host: this player has started the program anew, or comes back from elsewhere */
void roll_lead(rollback *r);             /* the host is gone, this computer decides from now on */
void roll_follow(rollback *r, int anew);                 /* another computer decides now; anew: it may have decided otherwise, so begin at the start */
void roll_look(const rollback *r, roll_state *out);
int roll_sum(const rollback *r, int step, unsigned *sum);        /* the check sum after this step, 0 = not known (any more) */
int roll_decided(const rollback *r, int step, race_hand hand[RACE_CARS]);       /* what counted there: people, -1 = not known */
extern int roll_spoil;                   /* netcheck: the last computer makes a mistake in this step */
extern int roll_dump;                    /* netcheck: the engine's memory after this decided step goes to net<seat>.mem */
int net_check(const char *game_dir, int n, char **arg);  /* netcheck.c */
#endif
