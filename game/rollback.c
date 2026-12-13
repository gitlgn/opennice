/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - a race that several computers compute together, see rollback.h. */
#include <stdlib.h>
#include <string.h>
#include "rollback.h"

#define RING   4096                      /* steps that are remembered, half of them behind the present: 34 s */
#define AHEAD  60                        /* a client never guesses further than this */
#define GONE   180                       /* so long without a message: the computer takes the wheel */
#define MOST   240                       /* own inputs in a client's message */
#define SUMS   16
#define KEYS   0x3ff
#define AT(n)  ((n) & (RING - 1))
#define BIT(c) (1 << (c))

struct rollback {
    int host, seat, wait;
    int all, people;                     /* who takes part; who drives by hand now */
    int now, sure, at;                   /* at: the step of the kept race, sure or a little before */
    int tick, again, lost, apart;
    race_hand hand[RING][RACE_CARS];     /* decided up to sure, after that what is known */
    unsigned char have[RING], who[RING]; /* bits: inputs that are there; people of decided steps */
    int upto[RACE_CARS];                 /* host: before this step all inputs of the seat are there or decided */
    int top[RACE_CARS];                  /* host: its newest input */
    int got[RACE_CARS];                  /* host: decided steps the seat has */
    int heard[RACE_CARS];                /* own tick of the last message */
    int stamp[RACE_CARS];                /* the other side's tick in it */
    int seen;                            /* client: before this step the host has the own inputs */
    float drift;                         /* client: the host's present minus the own */
    struct { int step; unsigned sum; } sum[SUMS];
    race_kept *kept;
};

int roll_dump;

rollback *roll_open(int host, int seat, int people, int wait)
{
    rollback *r = calloc(1, sizeof *r);
    if (!r)
        return NULL;
    r->host = host, r->seat = seat, r->all = r->people = people & 0xff, r->wait = wait;
    race_watch(seat);
    if ((r->kept = race_keep(NULL)) == NULL)
        free(r), r = NULL;
    return r;
}

void roll_close(rollback *r)
{
    if (r)
        race_forget(r->kept), free(r);
}

static void decide(rollback *r)                          /* host: which steps are settled, and who drives by hand */
{
    int c;
    for (c = 0; c < RACE_CARS; c++)
        if (c != r->seat && r->all & BIT(c)) {
            if (r->tick - r->heard[c] > GONE)
                r->people &= ~BIT(c);
            else if (r->top[c] >= r->now - r->wait)      /* back, and in time */
                r->people |= BIT(c);
        }
    while (r->sure < r->now) {
        int n = r->sure, missing = r->people & ~r->have[AT(n)];
        if (missing && r->now - n <= r->wait)
            break;
        for (c = 0; c < RACE_CARS; c++)
            if (missing & BIT(c) && n)
                r->hand[AT(n)][c] = r->hand[AT(n - 1)][c];
        r->who[AT(n)] = (unsigned char)r->people;
        r->sure++;
    }
    for (c = 0; c < RACE_CARS; c++)
        if (r->upto[c] < r->sure)
            r->upto[c] = r->sure;
}

/* from the kept race through the decided steps, keeps that, and on to the present with guesses */
static int compute(rollback *r)
{
    race_hand last[RACE_CARS];
    int n, c;
    memset(last, 0, sizeof last);
    race_heard(r->at);
    race_back(r->kept);
    if (r->at)
        memcpy(last, r->hand[AT(r->at - 1)], sizeof last);
    for (n = r->at, r->again = 0; n < r->now; n++, r->again++) {
        for (c = 0; c < RACE_CARS; c++)
            if (n < r->sure || r->have[AT(n)] & BIT(c))
                last[c] = r->hand[AT(n)][c];
        race_step_all(last, n < r->sure ? r->who[AT(n)] : r->people);
        if (race_error())
            return 0;
        if (n + 1 > r->sure)
            continue;
        if (n + 1 == roll_dump) {
            char file[16] = "net0.mem";
            file[3] = (char)('0' + r->seat);
            race_dump(file);
        }
        if ((n + 1) % ROLL_RATE == 0) {
            int k = (n + 1) / ROLL_RATE % SUMS;
            r->sum[k].step = n + 1, r->sum[k].sum = race_sum(0);
        }
        if (n + 1 == r->sure && !race_keep(r->kept))
            return 0;
    }
    r->at = r->sure;
    return 1;
}

int roll_tick(rollback *r, const race_input *in)
{
    race_hand mine = race_to_hand(in);
    int steps = 1;
    r->tick++;
    if (!r->host) {                                      /* follow the host's clock: gently, or at once when far away */
        if (r->drift > 10 || r->drift < -10)
            steps = 1 + (int)r->drift;
        else if (r->drift > 1.5f || r->drift < -1.5f)
            steps = r->drift > 0 ? 2 : 0;
        if (steps > r->sure + AHEAD - r->now)
            steps = r->sure + AHEAD - r->now;
        if (steps < r->sure - r->now)                    /* the present is never behind what is decided */
            steps = r->sure - r->now;
        if (steps < 0)
            steps = 0;
        r->drift -= steps - 1;
    }
    for (; steps > 0; steps--, r->now++) {
        int n = AT(r->now), far = AT(r->now + RING / 2);
        if (r->now >= r->sure)
            r->hand[n][r->seat] = mine, r->have[n] |= BIT(r->seat);
        memset(r->hand[far], 0, sizeof r->hand[far]), r->have[far] = r->who[far] = 0;
    }
    if (r->host)
        decide(r);
    return compute(r);
}

/* ---- messages: all numbers little-endian, every one is checked when it is read ---- */
static unsigned char *put(unsigned char *p, unsigned v, int n) { while (n--) *p++ = (unsigned char)v, v >>= 8; return p; }
static unsigned get(const unsigned char **p, int n)
{
    unsigned v = 0;
    int i;
    for (i = 0; i < n; i++)
        v |= (unsigned)*(*p)++ << 8 * i;
    return v;
}
static unsigned char *put_hand(unsigned char *p, race_hand h) { return put(put(put(p, h.keys, 2), (unsigned char)h.steer, 1), (unsigned char)h.pedal, 1); }
static int get_hand(const unsigned char **p, race_hand *h)
{
    h->keys = (unsigned short)get(p, 2), h->steer = (signed char)get(p, 1), h->pedal = (signed char)get(p, 1);
    return !(h->keys & ~KEYS) && h->steer >= -RACE_AXIS && h->pedal >= -RACE_AXIS;
}
static int bits(int v) { int n = 0; for (; v; v &= v - 1) n++; return n; }

static unsigned char *put_sum(const rollback *r, unsigned char *p)       /* the newest check sum */
{
    int step = r->sure / ROLL_RATE * ROLL_RATE, k = step / ROLL_RATE % SUMS;
    if (!step || r->sum[k].step != step)
        return put(put(p, 0, 4), 0, 4);
    return put(put(p, (unsigned)step, 4), r->sum[k].sum, 4);
}

static void check_sum(rollback *r, int from, const unsigned char *p)
{
    int step = (int)get(&p, 4);
    unsigned sum = get(&p, 4), own;
    if (step > 0 && roll_sum(r, step, &own) && own != sum)
        r->apart |= BIT(from);
}

#define HEAD_CLIENT 14
#define HEAD_HOST   20

int roll_write(rollback *r, int to, unsigned char *out)
{
    unsigned char *p = out;
    int n, c, first;
    if (!r->host) {                                      /* 1, tick, decided steps it has, first own input, their number */
        first = r->seen > r->sure ? r->seen : r->sure;
        if (first > r->now)
            first = r->now;
        if (r->now - first > MOST)
            first = r->now - MOST;
        p = put(put(put(put(put(p, 1, 1), (unsigned)r->tick, 4), (unsigned)r->sure, 4), (unsigned)first, 4), (unsigned)(r->now - first), 1);
        for (n = first; n < r->now; n++)
            p = put_hand(p, r->hand[AT(n)][r->seat]);
        return (int)(put_sum(r, p) - out);
    }
    if (to < 0 || to >= RACE_CARS || to == r->seat || !(r->all & BIT(to)))
        return 0;
    {                                                    /* 2, present, own tick back, its age, inputs it has, first step, decided, known */
        int each = 1 + 4 * bits(r->all), room = (ROLL_MESSAGE - HEAD_HOST - 8) / each, sure, known, age = r->tick - r->heard[to];
        first = r->got[to];
        if (first < r->now - RING / 2 + 8)
            return (int)(put(p, 3, 1) - out);            /* too far behind */
        sure = r->sure - first < room ? r->sure - first : room;
        known = r->sure - first > room ? 0 : r->now - r->sure < room - sure ? r->now - r->sure : room - sure;
        p = put(put(put(put(p, 2, 1), (unsigned)r->now, 4), (unsigned)r->stamp[to], 4), age > 255 ? 255 : (unsigned)age, 1);
        p = put(put(p, (unsigned)r->upto[to], 4), (unsigned)first, 4), p = put(put(p, (unsigned)sure, 1), (unsigned)known, 1);
        for (n = first; n < first + sure; n++)
            for (p = put(p, r->who[AT(n)], 1), c = 0; c < RACE_CARS; c++)
                if (r->all & BIT(c))
                    p = put_hand(p, r->hand[AT(n)][c]);
        for (; n < first + sure + known; n++) {
            p = put(p, r->have[AT(n)] & r->all, 1);
            for (c = 0; c < RACE_CARS; c++)
                if (r->have[AT(n)] & r->all & BIT(c))
                    p = put_hand(p, r->hand[AT(n)][c]);
        }
        return (int)(put_sum(r, p) - out);
    }
}

static int read_client(rollback *r, int from, const unsigned char *in, int size)
{
    const unsigned char *p = in + 1;
    race_hand h[MOST];
    int tick, got, first, count, i;
    if (size < HEAD_CLIENT + 8)
        return 0;
    tick = (int)get(&p, 4), got = (int)get(&p, 4), first = (int)get(&p, 4), count = (int)get(&p, 1);
    if (count > MOST || size != HEAD_CLIENT + 4 * count + 8 || tick < 0 || got < 0 || got > r->sure || first < 0 || first > r->now + AHEAD
        || tick > r->stamp[from] + 2 * (r->tick - r->heard[from]) + 10 * GONE)
        return 0;
    for (i = 0; i < count; i++)
        if (!get_hand(&p, &h[i]))
            return 0;
    if (tick <= r->stamp[from])                          /* overtaken by a newer one, or the same again */
        return 1;
    r->stamp[from] = tick, r->heard[from] = r->tick;
    if (got > r->got[from])
        r->got[from] = got;
    for (i = 0; i < count; i++) {
        int n = first + i;
        if (n > r->top[from])                            /* also when late: shows that the player is back */
            r->top[from] = n;
        if (n < r->sure || n >= r->now + 4 * AHEAD || r->have[AT(n)] & BIT(from))
            continue;                                    /* too late, too early, or known */
        r->hand[AT(n)][from] = h[i], r->have[AT(n)] |= BIT(from);
    }
    while (r->upto[from] < r->now + 4 * AHEAD && r->have[AT(r->upto[from])] & BIT(from))
        r->upto[from]++;
    check_sum(r, from, p);
    return 1;
}

static int read_host(rollback *r, const unsigned char *in, int size)
{
    const unsigned char *p = in + 1, *steps;
    int now, tick, age, seen, first, sure, known, n, c, pass;
    if (size == 1 && in[0] == 3)
        return r->lost = 1;
    if (size < HEAD_HOST + 8)
        return 0;
    now = (int)get(&p, 4), tick = (int)get(&p, 4), age = (int)get(&p, 1), seen = (int)get(&p, 4), first = (int)get(&p, 4);
    sure = (int)get(&p, 1), known = (int)get(&p, 1), steps = p;
    if (now < 0 || now > 1 << 28 || tick < 0 || tick > r->tick || seen < 0 || first < 0 || first + sure + known > now)
        return 0;
    if (first > r->sure || (tick && tick < r->stamp[0]))
        return 1;                                        /* nothing new */
    for (pass = 0; pass < 2; pass++) {                   /* looks first, then takes it */
        p = steps;
        for (n = first; n < first + sure + known; n++) {
            int decided = n < first + sure, who, there;
            if (in + size - p < 1)
                return 0;
            who = (int)get(&p, 1), there = decided ? r->all : who;
            if (who & ~r->all || in + size - p < 4 * bits(there))
                return 0;
            if (pass && n >= r->sure && decided)
                r->who[AT(n)] = (unsigned char)who;
            for (c = 0; c < RACE_CARS; c++)
                if (there & BIT(c)) {
                    race_hand h;
                    if (!get_hand(&p, &h))
                        return 0;
                    if (pass && n >= r->sure && n < r->sure + RING / 2 && (decided || c != r->seat))
                        r->hand[AT(n)][c] = h, r->have[AT(n)] |= BIT(c);
                }
        }
        if (in + size - p != 8)
            return 0;
    }
    if (first + sure > r->sure)
        r->sure = first + sure, r->people = r->who[AT(r->sure - 1)];
    if (seen > r->seen)
        r->seen = seen;
    if (tick) {
        float way = (float)(r->tick - tick - age) / 2, d;
        d = now + (way > 0 ? way : 0) - r->now;
        r->drift = !r->stamp[0] || d - r->drift > 20 || d - r->drift < -20 ? d : r->drift + 0.1f * (d - r->drift);
        r->stamp[0] = tick;
    }
    r->heard[0] = r->tick, r->lost = 0;
    check_sum(r, 0, p);
    return 1;
}

int roll_read(rollback *r, int from, const unsigned char *in, int size)
{
    if (from < 0 || from >= RACE_CARS || from == r->seat || !(r->all & BIT(from)) || size < 1 || size > ROLL_MESSAGE)
        return 0;
    if (r->host)
        return in[0] == 1 && read_client(r, from, in, size);
    return from == 0 && (in[0] == 2 || in[0] == 3) && read_host(r, in, size);
}

/* ---- */
void roll_look(const rollback *r, roll_state *o)
{
    int c;
    memset(o, 0, sizeof *o);
    o->now = r->now, o->sure = r->sure, o->people = r->people, o->again = r->again, o->apart = r->apart, o->lost = r->lost;
    o->behind = (int)r->drift;
    for (c = 0; c < RACE_CARS; c++)
        if (c != r->seat && (r->host ? r->all & BIT(c) : c == 0) && r->tick - r->heard[c] > o->silent)
            o->silent = r->tick - r->heard[c];
}

int roll_sum(const rollback *r, int step, unsigned *sum)
{
    int k = step / ROLL_RATE % SUMS;
    *sum = r->sum[k].sum;
    return step > 0 && step % ROLL_RATE == 0 && r->sum[k].step == step;
}

int roll_decided(const rollback *r, int step, race_hand hand[RACE_CARS])
{
    if (step < 0 || step >= r->sure || step < r->now - RING / 2 + 8)
        return -1;
    memcpy(hand, r->hand[AT(step)], sizeof r->hand[0]);
    return r->who[AT(step)];
}
