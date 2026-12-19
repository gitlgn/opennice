/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - test of rollback.c without a network: several computers in one program, their messages travel through a
 * made-up bad line. All take turns on the one engine (each goes back to its own kept race first). At the end every
 * check sum has to agree, also with a plain run of the decided inputs without any guessing.
 *   <game dir> --check-net track level car,car,... people steps [name=number ...]
 * delay, jitter (ms, one way), loss (percent), cut (s: one computer is off for so long), wait (steps), items, weather,
 * mode (4 = death match, 5 = fox hunt), seed, dump (step: memory to files), fma (0: compute
 * like an older processor; the last line has to stay the same), anew (1: after the cut the last computer has started the
 * program again), gone (s: the host breaks down, 3 s later the one who knows most decides), home (s after that: the old
 * host is there again), spoil (step: the last computer makes a mistake there),
 * garbage (percent: damaged copies on top; then only "no crash" counts). */
#define _CRT_SECURE_NO_WARNINGS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rollback.h"

#define LINES 8192
typedef struct { int due, from, to, size; unsigned char data[ROLL_MESSAGE]; } letter;
static letter *g_mail;
static unsigned g_dice = 1;
static unsigned dice(void) { g_dice ^= g_dice << 13, g_dice ^= g_dice >> 17, g_dice ^= g_dice << 5; return g_dice; }
static int chance(int percent) { return (int)(dice() % 100) < percent; }

static void post(int now, int from, int to, const unsigned char *data, int size, int due)
{
    static int at;
    int i;
    for (i = 0; i < LINES && g_mail[at].due; i++)
        at = (at + 1) % LINES;
    g_mail[at].due = now + due + 1, g_mail[at].from = from, g_mail[at].to = to, g_mail[at].size = size;
    memcpy(g_mail[at].data, data, (size_t)size);
}

static race_input driver(int c, int t)                   /* somebody who drives badly and presses everything */
{
    race_input in = {0};
    float x = t / 60.0f + c * 7.3f;
    in.steer = 0.6f * sinf(x * 1.1f) * sinf(x * 0.37f + c), in.pedal = sinf(x * 0.21f) > -0.9f ? 1.0f : -1.0f;
    if ((t + 100 * c) % 400 > 350)
        in.keys |= RACE_RESET;
    if ((t + 37 * c) % 90 < 12)
        in.keys |= RACE_FIRE;
    if ((t + 53 * c) % 150 < 5)
        in.keys |= RACE_NEXT_ITEM;
    if (t % 700 < 20)
        in.keys |= RACE_HANDBRAKE;
    if (c & 1)                                           /* changes gears by hand */
        in.keys |= t % 180 < 6 ? RACE_GEAR_UP : 0;
    return in;
}

int net_check(const char *dir, int n, char **arg)
{
    race_options o = {0};
    rollback *r[RACE_CARS] = {0};
    race_kept *start;
    int set[16] = {60, 20, 5, 0, 15, 1, 0, 0, 1, 0, 0, 1}, lead = 0, people, steps, t, c, i, k, bad = 0, most = 0, size = 0, letters = 0, sent = 0, refused = 0, worst = 0;
    static const char *const name[16] = {"delay", "jitter", "loss", "cut", "wait", "items", "weather", "mode", "seed", "garbage", "dump", "fma", "anew", "gone", "home", "spoil"};
    static unsigned sums[4096][RACE_CARS];
    static race_hand (*log)[RACE_CARS];
    static short *who;
    const char *what;
    char *s;
    LARGE_INTEGER f, a, b;
    double slow = 0, all = 0;
    snprintf(o.track, sizeof o.track, "%s", arg[0]), snprintf(o.level, sizeof o.level, "%s", arg[1]);
    for (s = strtok(arg[2], ","); s && o.ncars < RACE_CARS; s = strtok(NULL, ","), o.ncars++)
        snprintf(o.car[o.ncars].car, sizeof o.car[0].car, "%s", s), o.grid[o.ncars] = o.ncars + 1, o.gears_by_hand[o.ncars] = o.ncars & 1;
    people = atoi(arg[3]), steps = atoi(arg[4]);
    for (i = 5; i < n; i++)
        for (k = 0; k < 16; k++)
            if (!strncmp(arg[i], name[k], strlen(name[k])) && arg[i][strlen(name[k])] == '=')
                set[k] = atoi(arg[i] + strlen(name[k]) + 1);
    if (people < 2 || people > o.ncars || steps < 60 || steps / ROLL_RATE >= 4096)
        return fprintf(stderr, "2 people at least, and as many cars\n"), 1;
    roll_dump = set[10], roll_spoil = set[15];
    if (!set[11])
        _set_FMA3_enable(0);
    o.people = (1 << people) - 1, o.laps = 3, o.strength = 80, o.damage = 1, o.items = set[5], o.weather = set[6], o.death = set[7] == 4, o.hunt = set[7] == 5;
    o.alone = 1, o.seed = (unsigned)set[8] * 7919, g_dice = o.seed | 1;
    if ((what = race_start(dir, &o, NULL)) != NULL)
        return fprintf(stderr, "%s\n", what), 1;
    g_mail = calloc(LINES, sizeof *g_mail), log = calloc((size_t)steps, sizeof *log), who = calloc((size_t)steps, sizeof *who);
    if (!g_mail || !log || !who || (start = race_keep(NULL)) == NULL)
        return 1;
    for (c = 0; c < people; c++) {
        race_back(start);
        if ((r[c] = roll_open(c == 0, c, o.people, set[4])) == NULL)
            return 1;
    }
    QueryPerformanceFrequency(&f);
    for (t = 0; t < steps * 2; t++) {
        roll_state st;
        int done = 1;
        for (i = 0; i < LINES; i++)                      /* the post arrives */
            if (g_mail[i].due && g_mail[i].due <= t) {
                if (g_mail[i].from != lead && g_mail[i].to != lead)
                    ;
                else if (!roll_read(r[g_mail[i].to], g_mail[i].from, g_mail[i].data, g_mail[i].size))
                    refused++;
                g_mail[i].due = 0;
            }
        if (set[13] && t == 60 * set[13] + 180) {        /* who knows most? */
            for (c = 1, lead = 0; c < people; c++) {
                roll_look(r[c], &st);
                if (!lead || st.sure > i)
                    lead = c, i = st.sure;
            }
            for (c = 1; c < people; c++)
                c == lead ? roll_lead(r[c]) : roll_follow(r[c], 0);
            for (k = i; k < steps; k++)
                who[k] = 0;
            printf("computer %d decides from step %d on\n", lead, i);
        }
        if (set[13] && set[14] && t == 60 * (set[13] + set[14]) + 180)
            roll_follow(r[0], 1);
        if (set[12] && t == 600 + 60 * set[3]) {         /* a new program: knows nothing */
            roll_close(r[people - 1]), race_back(start);
            if ((r[people - 1] = roll_open(0, people - 1, o.people, set[4])) == NULL)
                return 1;
            roll_return(r[lead], people - 1);
        }
        for (c = 0; c < people; c++) {
            unsigned char m[ROLL_MESSAGE];
            int off = (c == people - 1 && t > 600 && t < 600 + 60 * set[3]) || (set[13] && !c && t > 60 * set[13] && (!set[14] || t < 60 * (set[13] + set[14]) + 180));
            double ms;
            race_input in = driver(c, t);
            if (off) {                                   /* even its program stands still */
                done &= set[13] && !c && !set[14];
                continue;
            }
            QueryPerformanceCounter(&a);
            if (!roll_tick(r[c], &in))
                return fprintf(stderr, "computer %d broke off: %s\n", c, race_error() ? race_error() : "no memory"), 1;
            QueryPerformanceCounter(&b);
            ms = 1e3 * (double)(b.QuadPart - a.QuadPart) / f.QuadPart, all += ms, slow = ms > slow ? ms : slow;
            roll_look(r[c], &st);
            most = st.again > most ? st.again : most;
            if (t > 300 && !set[3] && c && abs(st.behind) > worst)
                worst = abs(st.behind);
            for (k = st.sure / ROLL_RATE; k > 0 && k > st.sure / ROLL_RATE - 8; k--)
                if (k < 4096)
                    roll_sum(r[c], k * ROLL_RATE, &sums[k][c]);
            for (k = (st.sure < steps ? st.sure : steps) - 1; c == lead && k >= 0 && !who[k]; k--)
                who[k] = (short)(roll_decided(r[c], k, log[k]) | 0x100);
            done &= st.sure >= steps;
            for (i = 0; i < people; i++) {               /* clients to the host, the host to everybody */
                int len, old = 0, delay;
                if (i == c || (c != lead && i != lead))
                    continue;
              more:
                len = old ? roll_history(r[c], i, m) : roll_write(r[c], i, m);
                if (!len)
                    continue;
                delay = (set[0] + (set[1] ? (int)(dice() % (unsigned)(2 * set[1] + 1)) - set[1] : 0)) * 60 / 1000;
                letters++, sent += len, size = len > size ? len : size;
                if (!chance(set[2]))
                    post(t, c, i, m, len, delay < 0 ? 0 : delay);
                if (chance(2))                           /* twice */
                    post(t, c, i, m, len, delay + 3);
                if (chance(set[9])) {
                    for (k = dice() % 6; k >= 0; k--)
                        m[dice() % (unsigned)len] = (unsigned char)dice();
                    post(t, c, i, m, chance(50) ? len : 1 + (int)(dice() % (unsigned)len), 1);
                }
                old = 1;
                if (c == lead)
                    goto more;
            }
        }
        if (done)
            break;
    }
    for (c = 0; c < people; c++) {
        roll_state st;
        roll_look(r[c], &st);
        printf("computer %d: present %d, decided %d, people %x, behind %d, apart %x, %d times from the start\n", c, st.now, st.sure, st.people, st.behind, st.apart, st.again_all);
        bad |= (c || !set[13] || set[14]) && (st.sure < steps || st.apart || st.back);
    }
    printf("%d ticks, %.2f ms a computer and tick, longest %.1f ms, at most %d steps computed again, clock off by at most %d steps\n", t, all / (t + 1.0) / people, slow, most, worst);
    printf("%d messages, %d bytes each, the longest %d, %d refused, kept race %d KB\n", letters, sent / (letters ? letters : 1), size, refused, (int)(race_kept_size(start = race_keep(start)) / 1024));
    if (set[9])
        return 0;
    /* the plain run */
    race_forget(start);
    if ((what = race_start(dir, &o, NULL)) != NULL || (start = race_keep(NULL)) == NULL)
        return fprintf(stderr, "%s\n", what ? what : "memory"), 1;
    for (t = 0, i = 0; t < steps; t++) {
        race_step_all(log[t], who[t] & 0xff);
        if (t + 1 == set[10])
            race_dump("net9.mem");
        if ((t + 1) % ROLL_RATE)
            continue;
        k = (t + 1) / ROLL_RATE;
        sums[k][RACE_CARS - 1] = people < RACE_CARS ? race_sum(0) : sums[k][RACE_CARS - 1];
        for (c = 0; c < people; c++)
            if (sums[k][c] && sums[k][c] != race_sum(0)) {
                if (i++ < 5)
                    printf("after step %d computer %d differs\n", t + 1, c);
                bad = 1;
            }
    }
    for (c = 0; c < o.ncars; c++) {
        race_standing q;
        race_stand(c, &q);
        printf("%d. %s%s lap %d, %.0f km/h%s\n", q.place, o.car[c].car, c < people ? " (by hand)" : "", q.lap, q.speed, q.wrecked ? ", wrecked" : "");
    }
    printf(bad ? "NOT the same race\n" : "the same race everywhere, %d check sums, the last %08x\n", steps / ROLL_RATE, race_sum(0));
    return bad;
}
