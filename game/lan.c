/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - races between computers in the same house, see lan.h. */
#define _CRT_SECURE_NO_WARNINGS
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "version.h"
#include "lan.h"
#include "seal.h"
#include "log.h"

#define ROOM   1400
#define PLAIN  9                         /* head of readable messages: "N2L1", kind, 4 bytes; this and LOOK, HERE up to "racing" never change */
#define HEAD   17                        /* of sealed ones: "N2L1", kind, the sender's name, counter */
#define ASK    160                       /* LOOK is so long that no answer is longer */
enum { M_LOOK = 1, M_HERE, M_JOIN, M_NO, M_LOBBY, M_ME, M_ROLL, M_LEAVE, M_HEIR, M_ALIVE, M_YIELD };
enum { NO_FULL = 1, NO_RACING, NO_VERSION, NO_FILES, NO_PASSWORD, NO_PATIENCE, NO_REMOVED, NO_LAST = NO_REMOVED };
#define GONE_LOBBY 8.0
#define GONE_RACE  34.0
#define GONE_HOST  25.0                  /* so long a client in a race waits for a host, old or new */
#define LINKS      256                   /* computers one can talk to in the life of a game */
#define JOINS      10                    /* answered tries to come in, per second */
#define WRONG      5                     /* wrong passwords, then the address waits */
#define WAIT       30.0
#define HEIR_ASKS  3.0                   /* s of silence: looks who else has lost the host */
#define HEIR_LEADS 6.0                   /* then one of those takes over */
#define HEIR_ALONE 12.0                  /* nobody else there */

lan_state g_lan;
int lan_cut;
static SOCKET g_sock = INVALID_SOCKET, g_door = INVALID_SOCKET;         /* door: a client that became host answers there, too */
typedef struct { struct sockaddr_in at; seal_link *l; double heard; } peer;
static seal_link *g_link[LINKS];
static int g_nlink, g_locked;
static unsigned char g_salt[SEAL_SALT];                  /* of the game, stays the same with another host */
static struct { unsigned ip; int wrong, removed; double until; } g_guest[64];        /* host: addresses that had a wrong password or were sent away */
static double g_budget[2], g_filled;                     /* host: answers left for those who look, for those who want in */
static peer g_peer[RACE_CARS], g_host;                   /* by seat; client: the host, g_peer only for its loss */
static struct { double heard; int sure; } g_heir[RACE_CARS];
static unsigned g_secret;                                /* of this race, known to all in it */
static int g_term, g_base, g_left;                       /* how many hosts there were; decided steps when this one began; the host said goodbye */
static double g_alive;                                   /* somebody still hears the host */
static struct { lan_game game; struct sockaddr_in at; double heard; unsigned char salt[SEAL_SALT], pub[SEAL_PUB]; } g_found[16];
static int g_nfound, g_wish, g_up;
static double g_now, g_next, g_since;
static race_options g_race;
static char g_name[LAN_NAME + 2];

/* ---- blocks of bytes ---- */
typedef struct { unsigned char b[ROOM]; int n, at, bad; } block;
static void w(block *m, unsigned v, int n) { for (; n-- && m->n < ROOM; v >>= 8) m->b[m->n++] = (unsigned char)v; }
static void ws(block *m, const char *s, int n) { int i, end = 0; for (i = 0; i < n; i++) end |= !s[end ? 0 : i], w(m, end ? 0 : (unsigned char)s[i], 1); }
static unsigned rd(block *m, int n)
{
    unsigned v = 0;
    int i;
    if (m->n - m->at < n)
        return m->bad = 1, 0;
    for (i = 0; i < n; i++)
        v |= (unsigned)m->b[m->at++] << 8 * i;
    return v;
}
static int within(block *m, int n, int min, int max)
{
    int v = (int)rd(m, n);
    if (v < min || v > max)
        m->bad = 1, v = min;
    return v;
}
static int none_or(block *m, int n, int min, int max) { int v = within(m, n, 0, max); return v && v < min ? m->bad = 1, 0 : v; }     /* as in the menus */
static void rs(block *m, char *out, int n, int file)     /* file: becomes part of a path, so only plain signs */
{
    int i;
    for (i = 0; i < n; i++)
        out[i] = (char)rd(m, 1);
    for (i = 0; i < n && out[i]; i++) {
        unsigned char c = (unsigned char)out[i];
        if (file ? !(c < 128 && (isalnum(c) || c == '_' || c == '-')) : c < 32 || c == 127)
            m->bad = 1;
    }
    out[n - (file || n < 2)] = 0, out[n - 1] = 0;
}
static void begin(block *m, int kind) { m->n = m->at = m->bad = 0; ws(m, "N2L1", 4), w(m, (unsigned)kind, 1), w(m, 0, 4); }
static void begin_sealed(block *m, int kind) { begin(m, kind), w(m, 0, 4), w(m, 0, 4); }
static void wb(block *m, const unsigned char *b, int n) { while (n--) w(m, *b++, 1); }
static void rb(block *m, unsigned char *b, int n) { while (n--) *b++ = (unsigned char)rd(m, 1); }

/* ---- network ---- */
static int home_address(const struct sockaddr_in *a)     /* private networks only */
{
    unsigned ip = ntohl(a->sin_addr.s_addr);
    return a->sin_family == AF_INET && (ip >> 24 == 10 || ip >> 24 == 127 || ip >> 16 == 0xc0a8 || ip >> 16 == 0xa9fe || ip >> 20 == 0xac1);
}
static void post(const block *m, const struct sockaddr_in *to)
{
    if (g_sock != INVALID_SOCKET && home_address(to) && !lan_cut)
        sendto(g_sock, (const char *)m->b, m->n, 0, (const struct sockaddr *)to, sizeof *to);
}
static unsigned chance(void) { unsigned v = 0; return seal_random(&v, sizeof v) && v ? v : 1; }

static void name_it(block *m, const seal_link *l) { int i; for (i = 0; i < 4; i++) m->b[5 + i] = (unsigned char)(l->own >> 8 * i); }
static void send_sealed(const block *m, const peer *to)
{
    block s = *m;                                        /* the same may go to others */
    if (!to->l || !to->at.sin_port)
        return;
    name_it(&s, to->l);
    if ((s.n = seal_close(to->l, s.b, HEAD, s.n, ROOM)) != 0)
        post(&s, &to->at);
}

static void forget_links(void)
{
    while (g_nlink)
        seal_part(g_link[--g_nlink]), free(g_link[g_nlink]);
}
static seal_link *link_named(unsigned id) { int i; for (i = 0; i < g_nlink; i++) if (g_link[i]->id == id) return g_link[i]; return NULL; }
static seal_link *link_to(const unsigned char *pub)      /* the one there is, or a new one */
{
    seal_link *l = link_named(pub[0] | pub[1] << 8 | pub[2] << 16 | (unsigned)pub[3] << 24);
    if (l)
        return memcmp(l->pub, pub, SEAL_PUB) ? NULL : l;
    if (g_nlink == LINKS || (l = malloc(sizeof *l)) == NULL)
        return NULL;
    if (!seal_meet(l, pub))
        return free(l), NULL;
    return g_link[g_nlink++] = l;
}
static void unlink_last(void) { seal_part(g_link[--g_nlink]), free(g_link[g_nlink]); }

static int bind_door(SOCKET s)                           /* where those who look for games ask */
{
    struct sockaddr_in a = {0};
    BOOL alone = TRUE;
    int i;
    a.sin_family = AF_INET, a.sin_addr.s_addr = INADDR_ANY;
    setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char *)&alone, sizeof alone);
    for (i = 0; i < 4; i++) {
        a.sin_port = htons((u_short)(LAN_PORT + i));
        if (!bind(s, (struct sockaddr *)&a, sizeof a))
            return 1;
    }
    return 0;
}

static void open_door(void)
{
    u_long on = 1;
    if (g_door != INVALID_SOCKET || (g_door = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP)) == INVALID_SOCKET)
        return;
    ioctlsocket(g_door, FIONBIO, &on);
    if (!bind_door(g_door))
        closesocket(g_door), g_door = INVALID_SOCKET;
}

static int open_socket(int server)
{
    struct sockaddr_in a = {0};
    u_long on = 1;
    BOOL yes = TRUE;
    DWORD got;
    BOOL no = FALSE;
    if (!g_up) {
        WSADATA d;
        if (WSAStartup(MAKEWORD(2, 2), &d))
            return 0;
        g_up = 1;
    }
    if (g_sock != INVALID_SOCKET)
        closesocket(g_sock);
    if ((g_sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP)) == INVALID_SOCKET)
        return 0;
    ioctlsocket(g_sock, FIONBIO, &on);
    setsockopt(g_sock, SOL_SOCKET, SO_BROADCAST, (const char *)&yes, sizeof yes);
    WSAIoctl(g_sock, _WSAIOW(IOC_VENDOR, 12), &no, sizeof no, NULL, 0, &got, NULL, NULL);    /* SIO_UDP_CONNRESET: nobody there is no error */
    a.sin_family = AF_INET, a.sin_addr.s_addr = INADDR_ANY;
    if (server ? bind_door(g_sock) : !bind(g_sock, (struct sockaddr *)&a, sizeof a))
        return 1;
    closesocket(g_sock), g_sock = INVALID_SOCKET;
    return 0;
}

static void shout(void)                                  /* "who has a game?" into every network of this computer */
{
    static char room[16384];
    ULONG size = sizeof room;
    IP_ADAPTER_INFO *a = (IP_ADAPTER_INFO *)room;
    struct sockaddr_in to = {0};
    block m;
    int i;
    begin(&m, M_LOOK), w(&m, LAN_PROTO, 2);
    while (m.n < ASK)
        w(&m, 0, 1);
    to.sin_family = AF_INET;
    for (i = 0; i < 4; i++) {
        to.sin_port = htons((u_short)(LAN_PORT + i));
        to.sin_addr.s_addr = htonl(INADDR_LOOPBACK), post(&m, &to);
    }
    if (GetAdaptersInfo(a, &size))
        return;
    for (; a; a = a->Next) {
        IP_ADDR_STRING *s;
        for (s = &a->IpAddressList; s; s = s->Next) {
            struct in_addr ip, mask;
            if (inet_pton(AF_INET, s->IpAddress.String, &ip) != 1 || inet_pton(AF_INET, s->IpMask.String, &mask) != 1 || !ip.s_addr)
                continue;
            for (i = 0; i < 4; i++)
                to.sin_port = htons((u_short)(LAN_PORT + i)), to.sin_addr.s_addr = ip.s_addr | ~mask.s_addr, post(&m, &to);
        }
    }
}

/* ---- what the messages say ---- */
static void put_choice(block *m, const lan_choice *c)
{
    ws(m, c->dir, 12), ws(m, c->level, 12), w(m, c->reverse, 1), w(m, c->weather, 1), w(m, c->laps, 1), w(m, c->opponents, 1), w(m, c->strength, 2);
    w(m, c->items | c->damage << 1 | c->nitro << 2 | c->trees << 3 | c->wait << 4 | c->funny << 5, 1), w(m, c->gravity, 2), w(m, c->grip, 2), w(m, c->field, 1);
    w(m, c->kind, 1), w(m, c->fox, 1), w(m, c->races, 1), w(m, c->items, 1);
}
static void get_choice(block *m, lan_choice *c)
{
    int bits;
    rs(m, c->dir, 12, 1), rs(m, c->level, 12, 1), c->reverse = within(m, 1, 0, 3), c->weather = within(m, 1, 0, 7), c->laps = within(m, 1, 1, 99);
    c->opponents = within(m, 1, 0, 7), c->strength = within(m, 2, 0, 120), bits = within(m, 1, 0, 63);
    c->items = bits & 1, c->damage = bits >> 1 & 1, c->nitro = bits >> 2 & 1, c->trees = bits >> 3 & 1, c->wait = bits >> 4 & 1, c->funny = bits >> 5;
    c->gravity = none_or(m, 2, 100, 300), c->grip = none_or(m, 2, 20, 100), c->field = within(m, 1, 0, 2);
    c->kind = within(m, 1, 0, 2), c->fox = within(m, 1, 0, RACE_CARS), c->races = within(m, 1, 0, 20), c->items = within(m, 1, 0, 2);
}
static void put_seat(block *m, const lan_seat *s)
{
    int k;
    ws(m, s->name, LAN_NAME), ws(m, s->car, 12), w(m, s->paint, 1), w(m, s->ready | s->gears << 1 | s->pedals << 2, 1), w(m, s->missing, 2), w(m, s->loaded, 2);
    for (k = 0; k < 8; k++)
        w(m, s->arms[k], 1);
}
static void get_seat(block *m, lan_seat *s)
{
    int bits;
    rs(m, s->name, LAN_NAME, 0), rs(m, s->car, 12, 1), s->paint = within(m, 1, 0, 255), bits = within(m, 1, 0, 7), s->missing = within(m, 2, 0, 0x1ff), s->loaded = within(m, 2, 0, 0xffff);
    s->ready = bits & 1, s->gears = bits >> 1 & 1, s->pedals = bits >> 2;
    for (bits = 0; bits < 8; bits++)
        s->arms[bits] = within(m, 1, 0, 22);
}
static void put_race(block *m, const race_options *o)
{
    int c;
    ws(m, o->track, 12), ws(m, o->level, 12), w(m, o->weather, 1), w(m, o->laps, 1), w(m, o->strength, 2), w(m, o->ncars, 1), w(m, o->people, 1);
    w(m, o->damage | o->items << 1 | o->reversed << 2 | o->mirrored << 3 | o->nitro << 4 | o->trees << 5 | o->realistic << 6 | o->alone << 7, 1);
    w(m, o->gravity, 2), w(m, o->grip, 2), w(m, o->seed, 4), w(m, (o->hunt ? 1 : o->death ? 2 : 0) | (o->n1plain != 0) << 2 | (o->n1arms_off != 0) << 3, 1);
    for (c = 0; c < o->ncars; c++)
        ws(m, o->car[c].car, 12), w(m, o->car[c].paint, 1), w(m, o->grid[c], 1), w(m, o->gears_by_hand[c] | o->pedals_apart[c] << 1, 1), ws(m, o->name[c], LAN_NAME);
    w(m, o->armed, 1);
    for (c = 0; c < o->ncars * 22 && o->armed; c++)      /* who has which: the host has drawn them */
        w(m, o->load[c / 22][c % 22] + 1, 2);
}
static void get_race(block *m, race_options *o)
{
    int c, bits, grids = 0;
    char name[12];
    memset(o, 0, sizeof *o);
    rs(m, o->track, 12, 1), rs(m, o->level, 12, 1), o->weather = within(m, 1, 0, 7), o->laps = within(m, 1, 1, 99), o->strength = within(m, 2, 0, 120);
    o->ncars = within(m, 1, 2, RACE_CARS), o->people = within(m, 1, 1, (1 << o->ncars) - 1), bits = (int)rd(m, 1);
    o->damage = bits & 1, o->items = bits >> 1 & 1, o->reversed = bits >> 2 & 1, o->mirrored = bits >> 3 & 1, o->nitro = bits >> 4 & 1, o->trees = bits >> 5 & 1;
    o->realistic = bits >> 6 & 1, o->alone = bits >> 7 & 1, o->gravity = none_or(m, 2, 100, 300), o->grip = none_or(m, 2, 20, 100), o->seed = rd(m, 4), bits = within(m, 1, 0, 14), o->n1plain = bits >> 2 & 1, o->n1arms_off = bits >> 3, bits &= 3, o->hunt = bits == 1, o->death = bits == 2;
    for (c = 0; c < o->ncars; c++) {
        rs(m, name, 12, 1), snprintf(o->car[c].car, sizeof o->car[c].car, "%s", name), o->car[c].paint = within(m, 1, 0, 255);
        o->grid[c] = within(m, 1, 1, o->ncars), grids |= 1 << o->grid[c], bits = within(m, 1, 0, 3), o->gears_by_hand[c] = bits & 1, o->pedals_apart[c] = bits >> 1;
        rs(m, o->name[c], LAN_NAME, 0);
        if (!name[0])
            m->bad = 1;
    }
    if (grids != (2 << o->ncars) - 2)                    /* every place once */
        m->bad = 1;
    o->armed = within(m, 1, 0, 1);
    for (c = 0; c < o->ncars * 22 && o->armed; c++)
        o->load[c / 22][c % 22] = (short)(within(m, 2, 0, 1000) - 1);
}

/* ---- the host ---- */
static void empty_seat(int c, const char *why)
{
    if (g_lan.seat[c].here)
        log_line("lan: seat %d is free again, %s", c, why);
    memset(&g_lan.seat[c], 0, sizeof g_lan.seat[c]), memset(&g_peer[c], 0, sizeof g_peer[c]);
}

static int racing(const rollback *r) { return r && g_lan.phase == LAN_RACING; }

static int was_here(const char *name)                    /* the seat this player left in the race that is on; -2 = not gone yet, it seems */
{
    int c, soon = -1;
    for (c = 0; c < g_race.ncars; c++) {
        char second[LAN_NAME + 2];
        snprintf(second, sizeof second, "%.13s %d", name, c + 1);
        if (c != g_lan.me && g_race.people >> c & 1 && (!strcmp(name, g_race.name[c]) || !strcmp(second, g_race.name[c]))) {
            if (!g_lan.seat[c].here || g_now - g_peer[c].heard > 2)
                return c;
            soon = -2;
        }
    }
    return soon;
}

static int seat_of(const seal_link *l)
{
    int c;
    for (c = 0; c < RACE_CARS; c++)
        if (c != g_lan.me && g_lan.seat[c].here && l && g_peer[c].l == l)
            return c;
    return -1;
}

static int guest(const struct sockaddr_in *at)           /* its line in the book; the oldest is given up for a new one */
{
    static int next;
    int i;
    for (i = 0; i < 64; i++)
        if (g_guest[i].ip == at->sin_addr.s_addr)
            return i;
    for (i = 0; i < 64 && g_guest[next = (next + 1) % 64].removed; i++)
        ;
    memset(&g_guest[next], 0, sizeof g_guest[next]), g_guest[next].ip = at->sin_addr.s_addr;
    return next;
}

static int afford(int what)                              /* so much per second and no more */
{
    if (g_now > g_filled) {
        double t = g_now - g_filled;
        g_budget[0] = fmin(g_budget[0] + 60 * t, 60), g_budget[1] = fmin(g_budget[1] + JOINS * t, 2 * JOINS), g_filled = g_now;
    }
    return g_budget[what] >= 1 ? g_budget[what]--, 1 : 0;
}

static void refuse(const struct sockaddr_in *to, int why)
{
    block a;
    begin(&a, M_NO), w(&a, (unsigned)why, 1), post(&a, to);
}

/* somebody wants in: readable is only the public key. Nothing of it is kept unless the rest can be opened with the password */
static void knock(block *m, const struct sockaddr_in *from, rollback *r)
{
    seal_link *l;
    lan_seat s = {0};
    int c, why, gi, removed, sim;
    unsigned char pub[SEAL_PUB];
    m->at = HEAD, rb(m, pub, SEAL_PUB);
    if (m->bad || link_named(pub[0] | pub[1] << 8 | pub[2] << 16 | (unsigned)pub[3] << 24) || !afford(1))
        return;                                          /* is in already, or was: a game is joined with new keys */
    gi = guest(from), removed = g_guest[gi].removed;
    if (removed || g_now < g_guest[gi].until) {
        refuse(from, removed ? NO_REMOVED : NO_PATIENCE);
        return;
    }
    if ((l = link_to(pub)) == NULL)
        return;
    if (!seal_open(l, m->b, HEAD + SEAL_PUB, m->n)) {
        unlink_last();
        if (++g_guest[gi].wrong >= WRONG)
            g_guest[gi].wrong = 0, g_guest[gi].until = g_now + WAIT, log_line("lan: too many wrong passwords from one address");
        refuse(from, NO_PASSWORD);
        return;
    }
    g_guest[gi].wrong = 0;
    m->n -= SEAL_TAG, sim = (int)rd(m, 2), get_seat(m, &s);
    if (m->bad || m->at != m->n) {
        unlink_last();
        return;
    }
    if (racing(r) && sim == LAN_VERSION && (c = was_here(s.name)) != -1) {
        if (c < 0) {
            unlink_last();                               /* asks again */
            return;
        }
        s.here = 1, s.ready = s.loaded = 0, strcpy(s.name, g_race.name[c]), g_lan.seat[c] = s;
        g_peer[c].at = *from, g_peer[c].l = l, g_peer[c].heard = g_now;
        roll_return(r, c);
        log_line("lan: seat %d comes back", c);
        return;
    }
    for (c = 0; c < RACE_CARS && (g_lan.seat[c].here || c == g_lan.me); c++)
        ;
    why = sim != LAN_VERSION ? NO_VERSION : g_lan.phase != LAN_LOBBY ? NO_RACING : c == RACE_CARS ? NO_FULL : 0;
    if (why) {
        unlink_last();
        refuse(from, why);
        return;
    }
    if (g_lan.done && (gi = was_here(s.name)) >= 0 && !g_lan.seat[gi].here)
        c = gi;                                          /* between two races of a series: the points are kept */
    else
        g_lan.points[c] = 0;
    s.here = 1, s.ready = 0, g_lan.seat[c] = s;
    g_peer[c].at = *from, g_peer[c].l = l, g_peer[c].heard = g_now;
    log_line("lan: somebody takes seat %d", c);
}

static void host_hears(block *m, int kind, const seal_link *l, const struct sockaddr_in *from, rollback *r)
{
    block a;
    int c, n;
    if (kind == M_LOOK) {
        int full = m->n >= ASK;                          /* an older version gets the beginning, which never changes */
        if (!afford(0))
            return;
        for (c = n = 0; c < RACE_CARS; c++)
            n += g_lan.seat[c].here;
        begin(&a, M_HERE), w(&a, LAN_PROTO, 2), w(&a, LAN_VERSION, 2), ws(&a, g_name, LAN_NAME);
        ws(&a, g_lan.choice.dir, 12), ws(&a, g_lan.choice.level, 12), w(&a, n, 1), w(&a, g_lan.phase != LAN_LOBBY, 1);
        if (full)
            w(&a, g_locked, 1), wb(&a, g_salt, SEAL_SALT), wb(&a, seal_own(), SEAL_PUB);
        post(&a, from);
        return;
    }
    if ((c = seat_of(l)) < 0)
        return;
    g_peer[c].at = *from;                                /* also when it has another address now: only this computer has the key */
    if (kind == M_LEAVE) {
        empty_seat(c, "left");
        return;
    }
    if (kind == M_ROLL) {
        if (racing(r) && g_lan.seat[c].loaded == g_lan.round && roll_read(r, c, m->b + m->at, m->n - m->at))
            g_peer[c].heard = g_now;
        return;
    }
    if (kind == M_ME) {
        lan_seat s = {0};
        int had = g_lan.seat[c].loaded;
        get_seat(m, &s);
        s.files.program = rd(m, 4), s.files.track = rd(m, 4), s.files.types = rd(m, 4);
        for (n = 0; n < RACE_CARS; n++)
            s.files.car[n] = rd(m, 4);
        if (m->bad || m->at != m->n)
            return;
        for (n = 0; n < RACE_CARS; n++)                  /* two of the same name: the seat makes the difference */
            if (n != c && g_lan.seat[n].here && !strcmp(g_lan.seat[n].name, s.name)) {
                char name[LAN_NAME + 2];
                snprintf(name, sizeof name, "%.13s %d", s.name, c + 1), strcpy(s.name, name);
                break;
            }
        s.here = 1, g_lan.seat[c] = s, g_peer[c].heard = g_now;
        if (racing(r) && had != g_lan.round && s.loaded == g_lan.round && memcmp(&s.files, &g_lan.seat[g_lan.me].files, sizeof s.files)) {
            begin_sealed(&a, M_NO), w(&a, NO_FILES, 1), send_sealed(&a, &g_peer[c]);
            empty_seat(c, "other files");
        }
    }
}

static void host_thinks(void)
{
    int c, n, all = 1;
    for (c = 0; c < RACE_CARS; c++)
        if (g_lan.seat[c].here && c != g_lan.me) {
            g_lan.seat[c].silent = (int)(g_now - g_peer[c].heard);
            if (g_lan.phase != LAN_RACING && g_now - g_peer[c].heard > (g_lan.phase == LAN_LOBBY ? GONE_LOBBY : GONE_RACE))
                empty_seat(c, "silent");
        }
    if (g_lan.phase != LAN_LOADING)
        return;
    if (g_lan.seat[g_lan.me].loaded == g_lan.round && !g_lan.seat[g_lan.me].files.program) {
        strcpy(g_lan.who, g_lan.seat[g_lan.me].name), g_lan.bad = "could not load the race|konnte das Rennen nicht laden";
        lan_over();
        return;
    }
    for (c = 0; c < RACE_CARS; c++) {
        const race_files *a = &g_lan.seat[g_lan.me].files, *b = &g_lan.seat[c].files;
        if (!g_lan.seat[c].here || !(g_race.people >> c & 1))
            continue;
        if (g_lan.seat[c].loaded != g_lan.round) {
            all = 0;
            continue;
        }
        if ((b->program && !memcmp(a, b, sizeof *a)) || g_lan.seat[g_lan.me].loaded != g_lan.round)
            continue;
        snprintf(g_lan.who, sizeof g_lan.who, "%s", g_lan.seat[c].name);
        g_lan.bad = !b->program ? "could not load the race|konnte das Rennen nicht laden" : a->program != b->program ? "has another n2_arc.exe|hat eine andere n2_arc.exe"
                  : a->track != b->track ? "has other files of this track|hat andere Dateien dieser Strecke" : "has other files of a car|hat andere Dateien eines Autos";
        for (n = 0; n < RACE_CARS; n++)
            if (a->car[n] != b->car[n])
                log_line("lan: files of car %d (%s) differ at seat %d", n, g_race.car[n].car, c);
        log_line("lan: seat %d: %.*s", c, (int)(strchr(g_lan.bad, '|') - g_lan.bad), g_lan.bad);
        lan_over();
        return;
    }
    if (all || g_now - g_since > 40)
        g_lan.phase = LAN_RACING, log_line("lan: the race runs");
}

/* ---- the client ---- */
static void ended(const char *why)
{
    log_line("lan: %.*s", (int)(strchr(why, '|') - why), why);
    lan_leave();
    g_lan.bad = why;
}

static int present(int here, int silent) { int n = 0; for (here &= ~silent; here; here &= here - 1) n++; return n; }

static void lead(rollback *r)                            /* this computer is the host now */
{
    roll_state st;
    int c;
    roll_look(r, &st), g_base = st.sure;
    g_lan.host = 1, g_lan.boss = g_lan.me, g_lan.broken = 0, g_left = 0, g_term++, g_next = 0;
    roll_lead(r);
    for (c = 0; c < RACE_CARS; c++)
        g_peer[c].heard = g_now - (g_now - g_heir[c].heard < 2 ? 0 : 3);
    open_door();
    log_line("lan: this computer is the host now (number %d), from step %d on", g_term + 1, g_base);
}

static void follow(rollback *r, int boss, int term, int anew)
{
    log_line("lan: seat %d is the host now (number %d)%s", boss, term + 1, anew && r ? ", the race from the start" : "");
    g_lan.host = 0, g_lan.boss = boss, g_term = term, g_lan.broken = 0, g_left = 0;
    if (r)
        roll_follow(r, anew);
}

static void look_for_heirs(rollback *r, double lost)
{
    block m;
    roll_state st;
    int c, best = g_lan.me, n = 0, most;
    roll_look(r, &st), most = st.sure;
    if (g_left ? 0 : lost < HEIR_ASKS)
        return;
    for (c = 0; c < RACE_CARS; c++) {
        if (c == g_lan.me || !(g_race.people >> c & 1) || !g_lan.seat[c].here)
            continue;
        begin_sealed(&m, M_HEIR), w(&m, g_lan.me, 1), w(&m, g_term, 2), w(&m, g_lan.round, 2), w(&m, st.sure, 4);
        if (c != g_lan.boss)
            send_sealed(&m, &g_peer[c]);
        if (c == g_lan.boss || g_now - g_heir[c].heard > 1.5)
            continue;
        n++;
        if (g_heir[c].sure > most || (g_heir[c].sure == most && c < best))
            best = c, most = g_heir[c].sure;
    }
    if (g_now - g_alive > 2 && best == g_lan.me && lost > (g_left ? 1 : n ? HEIR_LEADS : HEIR_ALONE))
        lead(r);
}

static void heirs_hear(block *m, int kind, const seal_link *l, const struct sockaddr_in *from, rollback *r)
{
    int c = within(m, 1, 0, RACE_CARS - 1), term = (int)rd(m, 2), round = (int)rd(m, 2), sure = (int)rd(m, 4);
    block a;
    if (m->bad || m->at != m->n || round != g_lan.round || c == g_lan.me || g_peer[c].l != l || !racing(r))
        return;
    if (kind == M_ALIVE) {
        if (term == g_term)
            g_alive = g_now;
        return;
    }
    g_peer[c].at = *from;
    if (g_lan.host)                                      /* he does not know yet: the lobby's message tells it */
        return;
    if (term == g_term && sure >= 0)
        g_heir[c].heard = g_now, g_heir[c].sure = sure;
    if (!g_left && g_now - g_host.heard < 1.5)
        begin_sealed(&a, M_ALIVE), w(&a, g_lan.me, 1), w(&a, g_term, 2), w(&a, g_lan.round, 2), w(&a, 0, 4), send_sealed(&a, &g_peer[c]);
}

static void client_hears(block *m, int kind, seal_link *l, const struct sockaddr_in *from, rollback *r)
{
    int c, n, other;
    if (kind == M_HERE && g_lan.phase == LAN_LOOKING) {
        lan_game g;
        g.proto = (int)rd(m, 2), g.sim = (int)rd(m, 2), rs(m, g.name, LAN_NAME, 0), rs(m, g.dir, 12, 1), rs(m, g.level, 12, 1);
        unsigned char salt[SEAL_SALT] = {0}, pub[SEAL_PUB] = {0};
        g.players = within(m, 1, 1, RACE_CARS), g.racing = within(m, 1, 0, 1), g.locked = 0;
        if (g.proto == LAN_PROTO)
            g.locked = within(m, 1, 0, 1), rb(m, salt, SEAL_SALT), rb(m, pub, SEAL_PUB);
        if (m->bad)
            return;
        for (n = 0; n < g_nfound; n++)
            if (g_found[n].at.sin_port == from->sin_port && (g_found[n].at.sin_addr.s_addr == from->sin_addr.s_addr || !strcmp(g_found[n].game.name, g.name)))
                break;                                   /* also when it answers from another of its networks */
        if (n == 16)
            return;
        if (n == g_nfound)
            g_nfound++, g_found[n].at = *from;
        g_found[n].game = g, g_found[n].heard = g_now, memcpy(g_found[n].salt, salt, sizeof salt), memcpy(g_found[n].pub, pub, sizeof pub);
        return;
    }
    if (kind == M_NO && !l && (g_lan.phase != LAN_JOINING || from->sin_addr.s_addr != g_host.at.sin_addr.s_addr || from->sin_port != g_host.at.sin_port))
        return;                                          /* readable only before one is in */
    other = g_lan.host || (l && l != g_host.l);
    if ((other && kind != M_LOBBY) || (!l && kind != M_NO))
        return;
    if (kind == M_NO) {
        n = within(m, 1, 1, NO_LAST);
        ended(n == NO_PASSWORD ? "Wrong password|Falsches Passwort" : n == NO_PATIENCE ? "Too many wrong passwords: wait half a minute|Zu viele falsche Passw\xf6rter: warte eine halbe Minute"
              : n == NO_REMOVED ? "The host has removed you|Der Veranstalter hat dich entfernt" : n == NO_FILES ? "Your files of this race are others than the host's|Deine Dateien zu diesem Rennen sind andere als beim Veranstalter" : n == NO_FULL ? "The game is full|Das Spiel ist voll" : n == NO_RACING ? "The race is on; try again later|Das Rennen l\xe4uft schon; versuche es sp\xe4ter"
              : "The host has another version of " N2_NAME "|Der Veranstalter hat eine andere Version von " N2_NAME);
        return;
    }
    if ((kind == M_LEAVE || kind == M_YIELD) && g_lan.phase == LAN_RACING) {       /* the race goes on without */
        if (!g_left)
            log_line("lan: the host %s", kind == M_LEAVE ? "leaves" : "gives up"), g_left = 1, g_host.heard = g_now, g_alive = 0;
        if (kind == M_LEAVE)
            g_lan.seat[g_lan.boss].here = 0;
        return;
    }
    if (kind == M_LEAVE) {
        ended("The host has closed the game|Der Veranstalter hat das Spiel beendet");
        return;
    }
    if (kind == M_ROLL) {
        if (racing(r) && roll_read(r, 0, m->b + m->at, m->n - m->at))
            g_host.heard = g_now;
        return;
    }
    if (kind == M_LOBBY) {
        static lan_seat s[RACE_CARS];
        race_options o;
        lan_choice ch;
        int phase = within(m, 1, LAN_LOBBY, LAN_RACING), me = within(m, 1, 0, RACE_CARS - 1), round = within(m, 2, 0, 0xffff), here = within(m, 1, 0, 255), silent = (int)rd(m, 1);
        int boss = within(m, 1, 0, RACE_CARS - 1), term = (int)rd(m, 2), base = (int)rd(m, 4);
        unsigned secret = rd(m, 4);
        int done = within(m, 1, 0, 20), points[RACE_CARS];
        struct sockaddr_in at[RACE_CARS];
        static unsigned char pub[RACE_CARS][SEAL_PUB];
        memset(s, 0, sizeof s), memset(&o, 0, sizeof o), memset(at, 0, sizeof at);
        for (c = 0; c < RACE_CARS; c++)
            points[c] = (int)rd(m, 2);
        get_choice(m, &ch);
        for (c = 0; c < RACE_CARS; c++)
            if (here >> c & 1)
                get_seat(m, &s[c]), s[c].here = 1, s[c].silent = silent >> c & 1 ? 3 : 0;
        for (c = 0; c < RACE_CARS; c++)
            if (here >> c & 1)
                at[c].sin_family = AF_INET, at[c].sin_addr.s_addr = rd(m, 4), at[c].sin_port = (u_short)rd(m, 2), rb(m, pub[c], SEAL_PUB);
        if (phase != LAN_LOBBY)
            get_race(m, &o);
        if (m->bad || m->at != m->n || me == boss || !(here >> boss & 1) || !(here >> me & 1) || base < 0)
            return;
        if (other) {                                     /* somebody else says to be the host of this race */
            roll_state st;
            int own = 0, hush = 0;
            if (g_lan.phase != LAN_RACING || phase == LAN_LOADING || secret != g_secret || me != g_lan.me || round != g_lan.round || boss == me || g_peer[boss].l != l)
                return;
            if (g_lan.host) {                            /* two after a broken line: more players count, then the lower seat */
                for (c = 0; c < RACE_CARS; c++)
                    own |= g_lan.seat[c].here << c, hush |= (c != me && g_now - g_peer[c].heard > 1) << c;
                n = present(here, silent) - present(own, hush);
                if (n < 0 || (n == 0 && me < boss)) {
                    if (term >= g_term)
                        g_term = term + 1, g_base = 0, g_next = 0;
                    return;
                }
            } else if (term < g_term || (!g_left && g_now - g_host.heard < 1.5))
                return;
            if (r)
                roll_look(r, &st);
            follow(r, boss, term, g_lan.host || term != g_term + 1 || !r || st.sure > base);
            g_host.l = l;
        }
        g_lan.done = done, memcpy(g_lan.points, points, sizeof points);
        g_host.at = *from, g_host.heard = g_now, g_lan.boss = boss, g_term = term, g_secret = secret, g_left = 0;
        for (c = 0; c < RACE_CARS; c++)
            if (c == boss)
                g_peer[c].at = *from, g_peer[c].l = l;
            else if (c != me && here >> c & 1) {
                if (at[c].sin_port)
                    g_peer[c].at = at[c];
                if (!g_peer[c].l || memcmp(g_peer[c].l->pub, pub[c], SEAL_PUB))
                    g_peer[c].l = link_to(pub[c]);
            }
        if (g_lan.phase == LAN_JOINING)
            log_line("lan: in the lobby, seat %d", me);
        else
            s[g_lan.me] = g_lan.seat[g_lan.me];          /* about myself I know best */
        g_lan.me = me, g_lan.choice = ch;
        if (g_lan.phase == LAN_JOINING)
            s[me] = g_lan.seat[0];
        memcpy(g_lan.seat, s, sizeof s), g_lan.seat[me].here = 1;
        if (phase >= LAN_LOADING && round != g_lan.round && g_lan.seat[me].loaded != round)
            g_race = o, g_lan.round = round, g_lan.phase = LAN_LOADING;
        else if (phase == LAN_RACING && round == g_lan.round && g_lan.seat[me].loaded == round)
            g_lan.phase = LAN_RACING;
        else if (phase == LAN_LOBBY || (g_lan.phase != LAN_LOADING && round != g_lan.round))
            g_lan.phase = LAN_LOBBY;
    }
}

/* ---- */
static void hear(block *m, const struct sockaddr_in *from, rollback *r)
{
    seal_link *l = NULL;
    unsigned id;
    int kind;
    m->at = 4, m->bad = 0;
    if (m->n < PLAIN || memcmp(m->b, "N2L1", 4))
        return;
    kind = (int)rd(m, 1), id = rd(m, 4);
    if (kind == M_JOIN) {
        if (g_lan.host && m->n > HEAD + SEAL_PUB)
            knock(m, from, r);
        return;
    }
    if (kind != M_LOOK && kind != M_HERE && !(kind == M_NO && g_lan.phase == LAN_JOINING && m->n < HEAD)) {
        if ((l = link_named(id)) == NULL || (m->n = seal_open(l, m->b, HEAD, m->n)) == 0)
            return;
        m->at = HEAD;
    }
    if (kind == M_HEIR || kind == M_ALIVE)
        heirs_hear(m, kind, l, from, r);
    else if (g_lan.host && kind != M_LOBBY)
        host_hears(m, kind, l, from, r);
    else if (kind != M_LOOK)
        client_hears(m, kind, l, from, r);
}

void lan_pump(double now, rollback *r)
{
    struct sockaddr_in from;
    block m;
    int c, n, len, budget, door = 0;
    g_now = now;
    if (g_lan.phase == LAN_OFF || g_sock == INVALID_SOCKET)
        return;
    for (budget = 2000; budget && g_sock != INVALID_SOCKET; budget--) {
        len = sizeof from;
        if ((n = recvfrom(door ? g_door : g_sock, (char *)m.b, ROOM, 0, (struct sockaddr *)&from, &len)) == SOCKET_ERROR) {
            if (WSAGetLastError() == WSAEWOULDBLOCK && (door || g_door == INVALID_SOCKET))
                break;
            door |= WSAGetLastError() == WSAEWOULDBLOCK;
            continue;                                    /* too long, or nobody there */
        }
        if (lan_cut || !home_address(&from))
            continue;
        m.n = n, hear(&m, &from, r);
    }
    if (g_lan.phase == LAN_OFF || now < g_next)
        return;
    g_next = now + (g_lan.phase == LAN_LOOKING ? 1.0 : g_lan.phase == LAN_RACING ? 0.25 : 0.1);
    if (g_lan.phase == LAN_LOOKING) {
        shout();
        for (n = 0; n < g_nfound;)
            if (now - g_found[n].heard > 4)
                g_found[n] = g_found[--g_nfound];
            else
                n++;
        return;
    }
    if (g_lan.host) {
        static const unsigned char none[SEAL_PUB];
        int here = 0, silent = 0;
        host_thinks();
        for (c = 0; c < RACE_CARS; c++)
            here |= g_lan.seat[c].here << c, silent |= (g_lan.seat[c].here && g_lan.seat[c].silent > 1) << c;
        for (n = 0; n < RACE_CARS; n++)
            if (g_lan.seat[n].here && n != g_lan.me && g_peer[n].at.sin_port) {
                int local = ntohl(g_peer[n].at.sin_addr.s_addr) >> 24 == 127;
                begin_sealed(&m, M_LOBBY), w(&m, g_lan.phase, 1), w(&m, n, 1), w(&m, g_lan.round, 2), w(&m, here, 1), w(&m, silent, 1);
                w(&m, g_lan.me, 1), w(&m, g_term, 2), w(&m, g_base, 4), w(&m, g_secret, 4), w(&m, g_lan.done, 1);
                for (c = 0; c < RACE_CARS; c++)
                    w(&m, g_lan.points[c], 2);
                put_choice(&m, &g_lan.choice);
                for (c = 0; c < RACE_CARS; c++)
                    if (g_lan.seat[c].here)
                        put_seat(&m, &g_lan.seat[c]);
                for (c = 0; c < RACE_CARS; c++)
                    if (g_lan.seat[c].here) {            /* an address of this very computer is of no use elsewhere */
                        int use = c != g_lan.me && (local || ntohl(g_peer[c].at.sin_addr.s_addr) >> 24 != 127);
                        w(&m, use ? g_peer[c].at.sin_addr.s_addr : 0, 4), w(&m, use ? g_peer[c].at.sin_port : 0, 2);
                        wb(&m, c == g_lan.me ? seal_own() : g_peer[c].l ? g_peer[c].l->pub : none, SEAL_PUB);
                    }
                if (g_lan.phase != LAN_LOBBY)
                    put_race(&m, &g_race);
                send_sealed(&m, &g_peer[n]);
            }
        return;
    }
    if (g_lan.phase == LAN_JOINING) {
        if (g_host.l) {
            begin_sealed(&m, M_JOIN), name_it(&m, g_host.l), wb(&m, seal_own(), SEAL_PUB), w(&m, LAN_VERSION, 2), put_seat(&m, &g_lan.seat[0]);
            if ((m.n = seal_close(g_host.l, m.b, HEAD + SEAL_PUB, m.n, ROOM)) != 0)
                post(&m, &g_host.at);
        }
        if (now - g_host.heard > 5)
            ended("The host does not answer|Der Veranstalter antwortet nicht");
        return;
    }
    begin_sealed(&m, M_ME), put_seat(&m, &g_lan.seat[g_lan.me]);
    w(&m, g_lan.seat[g_lan.me].files.program, 4), w(&m, g_lan.seat[g_lan.me].files.track, 4), w(&m, g_lan.seat[g_lan.me].files.types, 4);
    for (c = 0; c < RACE_CARS; c++)
        w(&m, g_lan.seat[g_lan.me].files.car[c], 4);
    send_sealed(&m, &g_host);
    g_lan.seat[g_lan.boss].silent = (int)(now - g_host.heard);
    g_lan.broken = g_lan.phase == LAN_RACING && (g_left || now - g_host.heard > 1.5) ? 1 + (int)(now - g_host.heard) : 0;
    if (g_lan.broken && r)
        look_for_heirs(r, now - g_host.heard);
    if (!g_lan.host && now - g_host.heard > (g_lan.phase == LAN_LOADING ? GONE_RACE : g_lan.phase == LAN_RACING ? g_left && !r ? 5 : g_alive > now - 2 ? 60 : GONE_HOST : GONE_LOBBY))
        ended("The host does not answer any more|Der Veranstalter antwortet nicht mehr");
}

void lan_post(rollback *r)
{
    block m;
    int c;
    if (g_lan.phase != LAN_RACING)
        return;
    if (!g_lan.host) {
        begin_sealed(&m, M_ROLL), m.n += roll_write(r, 0, m.b + m.n);
        send_sealed(&m, &g_host);
        return;
    }
    for (c = 0; c < RACE_CARS; c++) {
        int n;
        if (c == g_lan.me || !g_lan.seat[c].here || g_lan.seat[c].loaded != g_lan.round)
            continue;
        begin_sealed(&m, M_ROLL);
        for (n = roll_write(r, c, m.b + HEAD); n; n = roll_history(r, c, m.b + HEAD))
            m.n = HEAD + n, send_sealed(&m, &g_peer[c]);
    }
}

static int fresh(int phase, int host, const char *name)    /* 0 = Windows gives no keys */
{
    lan_seat mine = g_lan.seat[g_lan.me];
    memset(&g_lan, 0, sizeof g_lan), memset(g_peer, 0, sizeof g_peer);
    memset(&g_host, 0, sizeof g_host), memset(g_heir, 0, sizeof g_heir), g_secret = 0, g_term = g_base = g_left = 0, g_alive = 0;
    g_lan.phase = phase, g_lan.host = host, g_next = 0;
    g_lan.seat[0] = mine, g_lan.seat[0].ready = g_lan.seat[0].loaded = 0, memset(&g_lan.seat[0].files, 0, sizeof g_lan.seat[0].files);
    if (name)
        snprintf(g_name, sizeof g_name, "%.*s", LAN_NAME - 1, name[0] ? name : "?"), strcpy(g_lan.seat[0].name, g_name);
    forget_links(), memset(g_guest, 0, sizeof g_guest), g_filled = 0, g_budget[0] = g_budget[1] = 0, g_locked = 0;
    if (seal_begin())
        return 1;
    lan_leave();
    return 0;
}

int lan_look(void)
{
    lan_leave();
    if (!open_socket(0))
        return 0;
    g_nfound = 0;
    return fresh(LAN_LOOKING, 0, NULL);
}

int lan_games(lan_game *out, int most)
{
    int n;
    for (n = 0; n < g_nfound && n < most; n++)
        out[n] = g_found[n].game;
    return n;
}

int lan_open(const char *name, const char *password)
{
    lan_leave();
    if (!open_socket(1))
        return 0;
    if (!fresh(LAN_LOBBY, 1, name) || !seal_random(g_salt, sizeof g_salt) || !seal_password(password, g_salt)) {
        lan_leave();
        return 0;
    }
    g_lan.seat[0].here = 1, g_locked = password[0] != 0;
    log_line("lan: game opened");
    return 1;
}

int lan_join(int game, const char *name, const char *password)
{
    struct sockaddr_in at;
    if (g_lan.phase != LAN_LOOKING || game < 0 || game >= g_nfound)
        return 0;
    if (g_found[game].game.locked && !password[0]) {
        g_lan.bad = "This game has a password: type it above|Dieses Spiel hat ein Passwort: gib es oben ein";
        return 0;
    }
    at = g_found[game].at;
    if (!fresh(LAN_JOINING, 0, name))
        return 0;
    g_locked = g_found[game].game.locked, memcpy(g_salt, g_found[game].salt, sizeof g_salt);
    g_host.at = at, g_host.heard = g_now;
    if (seal_password(g_locked ? password : "", g_salt))
        g_host.l = link_to(g_found[game].pub);           /* without one: nobody answers */
    return 1;
}

void lan_remove(int c)
{
    block m;
    int g;
    if (!g_lan.host || c < 0 || c >= RACE_CARS || c == g_lan.me || !g_lan.seat[c].here)
        return;
    begin_sealed(&m, M_NO), w(&m, NO_REMOVED, 1);
    for (g = 0; g < 3; g++)
        send_sealed(&m, &g_peer[c]);
    g = guest(&g_peer[c].at), g_guest[g].removed = 1;
    empty_seat(c, "removed");
}

static void tell(int kind)                               /* only a courtesy: silence is noticed, too */
{
    block m;
    int c, k;
    for (k = 0; k < 3; k++)
        for (c = 0; c < (g_lan.host ? RACE_CARS : 1); c++)
            if (!g_lan.host || (c != g_lan.me && g_lan.seat[c].here))
                begin_sealed(&m, kind), send_sealed(&m, g_lan.host ? &g_peer[c] : &g_host);
}

void lan_score(const int points[RACE_CARS])
{
    int c;
    if (!g_lan.host || g_lan.phase != LAN_RACING)
        return;
    for (c = 0; c < RACE_CARS; c++)
        g_lan.points[c] = min(g_lan.points[c] + points[c], 0xffff);
    g_lan.done = min(g_lan.done + 1, 20);
}

void lan_yield(void)
{
    if (!g_lan.host || g_lan.phase != LAN_RACING)
        return;
    tell(M_YIELD);
    log_line("lan: gives the game to the others");
    g_lan.host = 0, g_lan.seat[g_lan.me].ready = 0;
    memset(&g_host, 0, sizeof g_host), g_host.heard = g_now - 2;
}

void lan_leave(void)
{
    if (g_lan.phase >= LAN_JOINING)
        tell(M_LEAVE);
    if (g_door != INVALID_SOCKET)
        closesocket(g_door), g_door = INVALID_SOCKET;
    if (g_sock != INVALID_SOCKET)
        closesocket(g_sock), g_sock = INVALID_SOCKET;
    g_lan.phase = LAN_OFF;
}

int lan_start(const race_options *o)
{
    int c;
    if (!g_lan.host || g_lan.phase != LAN_LOBBY)
        return 0;
    for (c = 0; c < RACE_CARS; c++)
        if (g_lan.seat[c].here && (g_lan.seat[c].missing || (c != g_lan.me && !g_lan.seat[c].ready)))
            return 0;
    if (g_lan.done >= g_lan.choice.races)
        g_lan.done = 0, memset(g_lan.points, 0, sizeof g_lan.points);
    g_race = *o, g_race.people = 0, g_lan.bad = NULL;
    for (c = 0; c < RACE_CARS; c++)
        g_race.people |= g_lan.seat[c].here << c;
    g_term = g_base = 0;
    do
        g_secret = chance();
    while (!g_secret);
    g_lan.round = g_lan.round % 0xffff + 1, g_lan.phase = LAN_LOADING, g_since = g_now, g_next = 0;
    return 1;
}

const race_options *lan_race(void)
{
    g_race.seat = g_lan.me;
    return &g_race;
}

void lan_loaded(const char *problem)
{
    lan_seat *s = &g_lan.seat[g_lan.me];
    memset(&s->files, 0, sizeof s->files);
    if (!problem)
        race_loaded(&s->files), s->files.program |= !s->files.program;
    s->loaded = g_lan.round, g_next = 0;
}

void lan_over(void)
{
    int c;
    if (g_lan.phase <= LAN_LOBBY)
        return;
    if (g_lan.host)
        g_lan.phase = LAN_LOBBY, g_next = 0;
    for (c = 0; c < RACE_CARS; c++)
        if (g_lan.host || c == g_lan.me)
            g_lan.seat[c].ready = 0;
}
