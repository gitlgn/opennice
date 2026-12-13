/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - a race that several computers compute together, see rollback.h. */
#include <stdlib.h>
#include <string.h>
#include "rollback.h"

#define RING   4096                      /* inputs that are not decided yet */
#define LONGEST (1 << 20)                /* steps of a race: 4.8 hours */
#define FAR    300                       /* so far behind the decided steps it is a way back, no longer a guess */
#define PACE   240                       /* steps in a tick on the way back */
#define BURST  6                         /* messages of old steps in a tick */
#define WINDOW 20000                     /* old steps that are under way at once */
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
    int tick, again, apart, spoiled, healed, anew;
    race_hand hand[RING][RACE_CARS];     /* what is known after the decided steps */
    unsigned char have[RING];            /* bits: inputs that are there */
    struct past { race_hand hand[RACE_CARS]; unsigned char who; } *past;     /* all decided steps; who: the people */
    int room;
    int upto[RACE_CARS];                 /* host: before this step all inputs of the seat are there or decided */
    int top[RACE_CARS];                  /* host: its newest input */
    int got[RACE_CARS];                  /* host: decided steps the seat has */
    int heard[RACE_CARS];                /* own tick of the last message */
    int sent[RACE_CARS], moved[RACE_CARS], burst[RACE_CARS];             /* host: old steps on their way to a seat */
    int stamp[RACE_CARS];                /* the other side's tick in it */
    int seen;                            /* client: before this step the host has the own inputs */
    float drift;                         /* client: the host's present minus the own */
    struct { int step; unsigned sum; } sum[SUMS];
    race_kept *kept, *start;
};

int roll_dump, roll_spoil;

rollback *roll_open(int host, int seat, int people, int wait)
{
    rollback *r = calloc(1, sizeof *r);
    if (!r)
        return NULL;
    r->host = host, r->seat = seat, r->all = r->people = people & 0xff, r->wait = wait;
    race_watch(seat);
    if ((r->kept = race_keep(NULL)) == NULL || (r->start = race_keep(NULL)) == NULL)
        roll_close(r), r = NULL;
    return r;
}

void roll_close(rollback *r)
{
    if (r)
        race_forget(r->kept), race_forget(r->start), free(r->past), free(r);
}

static int settle(rollback *r, const race_hand *h, int who)      /* one more decided step */
{
    if (r->sure == r->room) {
        struct past *p = r->room < LONGEST ? realloc(r->past, (size_t)(r->room + 18000) * sizeof *p) : NULL;
        if (!p)
            return 0;
        r->past = p, r->room += 18000;
    }
    memcpy(r->past[r->sure].hand, h, sizeof r->past->hand), r->past[r->sure++].who = (unsigned char)who;
    return 1;
}

static void advance(rollback *r)
{
    int far = AT(r->now++ + RING / 2);
    memset(r->hand[far], 0, sizeof r->hand[far]), r->have[far] = 0;
}

static int from_start(rollback *r)
{
    race_back(r->start);
    r->now = r->sure = r->at = r->anew = 0, r->people = r->all, r->drift = 0, r->healed++, r->apart = 0;
    memset(r->have, 0, sizeof r->have), memset(r->hand, 0, sizeof r->hand), memset(r->sum, 0, sizeof r->sum);
    return race_keep(r->kept) != NULL;
}

void roll_return(rollback *r, int c)
{
    if (c < 0 || c >= RACE_CARS)
        return;
    r->stamp[c] = r->got[c] = r->sent[c] = 0, r->top[c] = -RING, r->heard[c] = r->moved[c] = r->tick;
    r->people &= ~BIT(c) | BIT(r->seat);
}

void roll_lead(rollback *r)
{
    int c, people = r->people;
    for (c = 0; c < RACE_CARS; c++)
        if (c != r->seat)
            roll_return(r, c);
    r->host = 1, r->people = people | (r->all & BIT(r->seat)), r->apart = 0;
    for (c = 0; c < RACE_CARS; c++)
        r->upto[c] = r->sure;
}

void roll_follow(rollback *r, int anew)
{
    r->host = 0, r->seen = 0, r->stamp[0] = 0, r->heard[0] = r->tick, r->anew |= anew;
}

static int decide(rollback *r)                           /* host: which steps are settled, and who drives by hand */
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
                r->hand[AT(n)][c] = r->past[n - 1].hand[c];
        if (!settle(r, r->hand[AT(n)], r->people))
            return 0;
    }
    for (c = 0; c < RACE_CARS; c++)
        if (r->upto[c] < r->sure)
            r->upto[c] = r->sure;
    return 1;
}

/* from the kept race through the decided steps, keeps that, and on to the present with guesses */
static int compute(rollback *r)
{
    race_hand last[RACE_CARS];
    int n, c, far = r->sure - r->at > FAR, end = far ? r->at + PACE : r->now, keep = far ? end : r->sure;
    memset(last, 0, sizeof last);
    race_heard(r->at);
    race_back(r->kept);
    if (r->at)
        memcpy(last, r->past[r->at - 1].hand, sizeof last);
    race_mute(far);
    for (n = r->at, r->again = 0; n < end; n++, r->again++) {
        for (c = 0; c < RACE_CARS; c++)
            if (n < r->sure || r->have[AT(n)] & BIT(c))
                last[c] = n < r->sure ? r->past[n].hand[c] : r->hand[AT(n)][c];
        if (n + 1 == roll_spoil && n < r->sure && !r->spoiled && r->seat && r->all >> r->seat == 1)
            last[0].steer ^= 0x40, r->spoiled = 1;
        race_step_all(last, n < r->sure ? r->past[n].who : r->people);
        if (race_error())
            return 0;
        if (n + 1 > keep)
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
        if (n + 1 == keep && !race_keep(r->kept))
            return 0;
    }
    race_mute(0);
    r->at = keep;
    return 1;
}

int roll_tick(rollback *r, const race_input *in)
{
    race_hand mine = race_to_hand(in);
    int steps = 1;
    r->tick++, memset(r->burst, 0, sizeof r->burst);
    if (r->anew && !from_start(r))
        return 0;
    if (r->sure - r->at > FAR) {                         /* on the way back: as a recording in fast motion */
        if (!compute(r))
            return 0;
        for (steps = 1; r->now < r->at; steps--)
            advance(r);
        r->drift += steps;
        return 1;
    }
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
    for (; steps > 0; steps--, advance(r)) {
        int n = AT(r->now);
        if (r->now >= r->sure)
            r->hand[n][r->seat] = mine, r->have[n] |= BIT(r->seat);
    }
    if (r->host && !decide(r))
        return 0;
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
    if (step <= 0 || !roll_sum(r, step, &own))
        return;
    r->apart = own == sum ? r->apart & ~BIT(from) : r->apart | BIT(from);
    if (own != sum && !r->host && r->healed < 3)         /* from the start: the host's result counts */
        r->anew = 1;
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
        sure = r->sure - first < room ? r->sure - first : room;
        known = r->sure - first > room ? 0 : r->now - r->sure < room - sure ? r->now - r->sure : room - sure;
        p = put(put(put(put(p, 2, 1), (unsigned)r->now, 4), (unsigned)r->stamp[to], 4), age > 255 ? 255 : (unsigned)age, 1);
        p = put(put(p, (unsigned)r->upto[to], 4), (unsigned)first, 4), p = put(put(p, (unsigned)sure, 1), (unsigned)known, 1);
        for (n = first; n < first + sure; n++)
            for (p = put(p, r->past[n].who, 1), c = 0; c < RACE_CARS; c++)
                if (r->all & BIT(c))
                    p = put_hand(p, r->past[n].hand[c]);
        for (; n < first + sure + known; n++) {
            p = put(p, r->have[AT(n)] & r->all, 1);
            for (c = 0; c < RACE_CARS; c++)
                if (r->have[AT(n)] & r->all & BIT(c))
                    p = put_hand(p, r->hand[AT(n)][c]);
        }
        return (int)(put_sum(r, p) - out);
    }
}

/* 4, first step, their number; each: people, bits of the inputs that have changed, those inputs */
int roll_history(rollback *r, int to, unsigned char *out)
{
    static const race_hand none[RACE_CARS];
    const race_hand *last = none;
    unsigned char *p = out + 7;
    int c, n, first;
    if (!r->host || to < 0 || to >= RACE_CARS || to == r->seat || !(r->all & BIT(to)) || r->sure - r->got[to] < 60 || r->tick - r->heard[to] > 60)
        return 0;
    if (r->sent[to] < r->got[to] || r->tick - r->moved[to] > 30)
        r->sent[to] = r->got[to], r->moved[to] = r->tick;
    if (r->sent[to] >= r->sure || r->sent[to] - r->got[to] > WINDOW || r->burst[to]++ >= BURST)
        return 0;
    for (n = first = r->sent[to]; n < r->sure && p - out <= ROLL_MESSAGE - 2 - 4 * RACE_CARS; n++) {
        const struct past *s = &r->past[n];
        unsigned char *at = p + 1;
        for (*p = s->who, p += 2, *at = 0, c = 0; c < RACE_CARS; c++)
            if (r->all & BIT(c) && memcmp(&s->hand[c], &last[c], sizeof *last))
                *at |= BIT(c), p = put_hand(p, s->hand[c]);
        last = s->hand;
    }
    put(put(put(out, 4, 1), (unsigned)first, 4), (unsigned)(n - first), 2);
    r->sent[to] = n;
    return (int)(p - out);
}

static int read_history(rollback *r, const unsigned char *in, int size)
{
    const unsigned char *p = in + 1;
    int first, count, n, c, pass;
    if (size < 7)
        return 0;
    first = (int)get(&p, 4), count = (int)get(&p, 2);
    if (first < 0 || first > LONGEST)
        return 0;
    for (pass = 0; pass < 2; pass++) {                   /* looks first, then takes it */
        race_hand h[RACE_CARS];
        memset(h, 0, sizeof h), p = in + 7;
        for (n = first; n < first + count; n++) {
            int who, new;
            if (in + size - p < 2)
                return 0;
            who = *p++, new = *p++;
            if ((who | new) & ~r->all || in + size - p < 4 * bits(new))
                return 0;
            for (c = 0; c < RACE_CARS; c++)
                if (new & BIT(c) && !get_hand(&p, &h[c]))
                    return 0;
            if (pass && n == r->sure && !settle(r, h, who))
                return 0;
        }
        if (p != in + size)
            return 0;
    }
    if (r->sure)
        r->people = r->past[r->sure - 1].who;
    r->heard[0] = r->tick;
    return 1;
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
        || (r->stamp[from] && tick > r->stamp[from] + 2 * (r->tick - r->heard[from]) + 10 * GONE))
        return 0;
    for (i = 0; i < count; i++)
        if (!get_hand(&p, &h[i]))
            return 0;
    if (tick <= r->stamp[from])                          /* overtaken by a newer one, or the same again */
        return 1;
    r->stamp[from] = tick, r->heard[from] = r->tick;
    if (got > r->got[from])
        r->got[from] = got, r->moved[from] = r->tick;
    else if (got < r->got[from])                         /* begins anew; the newest message is right */
        r->got[from] = r->sent[from] = got;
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
            race_hand all[RACE_CARS] = {0};
            int decided = n < first + sure, who, there;
            if (in + size - p < 1)
                return 0;
            who = (int)get(&p, 1), there = decided ? r->all : who;
            if (who & ~r->all || in + size - p < 4 * bits(there))
                return 0;
            for (c = 0; c < RACE_CARS; c++)
                if (there & BIT(c)) {
                    race_hand h;
                    if (!get_hand(&p, &h))
                        return 0;
                    all[c] = h;
                    if (pass && !decided && n >= r->sure && n < r->now + RING / 2 && c != r->seat)
                        r->hand[AT(n)][c] = h, r->have[AT(n)] |= BIT(c);
                }
            if (pass && decided && n == r->sure && !settle(r, all, who))
                return 0;
        }
        if (in + size - p != 8)
            return 0;
    }
    if (r->sure)
        r->people = r->past[r->sure - 1].who;
    if (seen > r->seen)
        r->seen = seen;
    if (tick) {
        float way = (float)(r->tick - tick - age) / 2, d;
        d = now + (way > 0 ? way : 0) - r->now;
        r->drift = !r->stamp[0] || d - r->drift > 20 || d - r->drift < -20 ? d : r->drift + 0.1f * (d - r->drift);
        r->stamp[0] = tick;
    }
    r->heard[0] = r->tick;
    check_sum(r, 0, p);
    return 1;
}

int roll_read(rollback *r, int from, const unsigned char *in, int size)
{
    if (size < 1 || size > ROLL_MESSAGE)
        return 0;
    if (r->host)
        return from >= 0 && from < RACE_CARS && from != r->seat && r->all & BIT(from) && in[0] == 1 && read_client(r, from, in, size);
    return r->anew ? 1 : in[0] == 2 ? read_host(r, in, size) : in[0] == 4 && read_history(r, in, size);
}

/* ---- */
void roll_look(const rollback *r, roll_state *o)
{
    int c;
    memset(o, 0, sizeof *o);
    o->now = r->now, o->sure = r->sure, o->people = r->people, o->again = r->again, o->apart = r->apart, o->again_all = r->healed;
    o->back = r->sure - r->at > FAR ? 1 + (int)(99.0 * r->at / r->sure) : 0;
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
    if (step < 0 || step >= r->sure)
        return -1;
    memcpy(hand, r->past[step].hand, sizeof r->past->hand);
    return r->past[step].who;
}
