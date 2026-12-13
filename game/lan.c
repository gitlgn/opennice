/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - races between computers in the same house, see lan.h. */
#define _CRT_SECURE_NO_WARNINGS
#define _CRT_RAND_S
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "lan.h"
#include "log.h"

#define ROOM   1400
#define HEAD   9                         /* "N2L1", kind, token */
enum { M_LOOK = 1, M_HERE, M_JOIN, M_NO, M_LOBBY, M_ME, M_ROLL, M_LEAVE };
enum { NO_FULL = 1, NO_RACING, NO_VERSION };
#define GONE_LOBBY 8.0
#define GONE_RACE  34.0

lan_state g_lan;
static SOCKET g_sock = INVALID_SOCKET;
static struct { struct sockaddr_in at; unsigned token; double heard; } g_peer[RACE_CARS];     /* host: by seat; client: [0] */
static struct { lan_game game; struct sockaddr_in at; double heard; } g_found[16];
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
static void begin(block *m, int kind, unsigned token) { m->n = m->at = m->bad = 0; ws(m, "N2L1", 4), w(m, (unsigned)kind, 1), w(m, token, 4); }

/* ---- network ---- */
static int home_address(const struct sockaddr_in *a)     /* private networks only */
{
    unsigned ip = ntohl(a->sin_addr.s_addr);
    return a->sin_family == AF_INET && (ip >> 24 == 10 || ip >> 24 == 127 || ip >> 16 == 0xc0a8 || ip >> 16 == 0xa9fe || ip >> 20 == 0xac1);
}
static void post(const block *m, const struct sockaddr_in *to)
{
    if (g_sock != INVALID_SOCKET && home_address(to))
        sendto(g_sock, (const char *)m->b, m->n, 0, (const struct sockaddr *)to, sizeof *to);
}
static unsigned chance(void) { unsigned v = 1; rand_s(&v); return v; }

static int open_socket(int server)
{
    struct sockaddr_in a = {0};
    u_long on = 1;
    BOOL yes = TRUE;
    DWORD got;
    BOOL no = FALSE;
    int i;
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
    for (i = 0; i < (server ? 4 : 1); i++) {
        BOOL alone = TRUE;
        setsockopt(g_sock, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char *)&alone, sizeof alone);
        a.sin_port = htons((u_short)(server ? LAN_PORT + i : 0));
        if (!bind(g_sock, (struct sockaddr *)&a, sizeof a))
            return 1;
    }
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
    begin(&m, M_LOOK, 0), w(&m, LAN_PROTO, 2);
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
    w(m, c->items | c->damage << 1 | c->nitro << 2 | c->trees << 3 | c->wait << 4, 1), w(m, c->gravity, 2), w(m, c->grip, 2), w(m, c->field, 1);
}
static void get_choice(block *m, lan_choice *c)
{
    int bits;
    rs(m, c->dir, 12, 1), rs(m, c->level, 12, 1), c->reverse = within(m, 1, 0, 3), c->weather = within(m, 1, 0, 7), c->laps = within(m, 1, 1, 99);
    c->opponents = within(m, 1, 0, 7), c->strength = within(m, 2, 0, 300), bits = within(m, 1, 0, 31);
    c->items = bits & 1, c->damage = bits >> 1 & 1, c->nitro = bits >> 2 & 1, c->trees = bits >> 3 & 1, c->wait = bits >> 4;
    c->gravity = within(m, 2, 0, 1000), c->grip = within(m, 2, 0, 1000), c->field = within(m, 1, 0, 2);
}
static void put_seat(block *m, const lan_seat *s)
{
    ws(m, s->name, LAN_NAME), ws(m, s->car, 12), w(m, s->paint, 1), w(m, s->ready | s->gears << 1 | s->pedals << 2, 1), w(m, s->missing, 2), w(m, s->loaded, 2);
}
static void get_seat(block *m, lan_seat *s)
{
    int bits;
    rs(m, s->name, LAN_NAME, 0), rs(m, s->car, 12, 1), s->paint = within(m, 1, 0, 255), bits = within(m, 1, 0, 7), s->missing = within(m, 2, 0, 0x1ff), s->loaded = within(m, 2, 0, 0xffff);
    s->ready = bits & 1, s->gears = bits >> 1 & 1, s->pedals = bits >> 2;
}
static void put_race(block *m, const race_options *o)
{
    int c;
    ws(m, o->track, 12), ws(m, o->level, 12), w(m, o->weather, 1), w(m, o->laps, 1), w(m, o->strength, 2), w(m, o->ncars, 1), w(m, o->people, 1);
    w(m, o->damage | o->items << 1 | o->reversed << 2 | o->mirrored << 3 | o->nitro << 4 | o->trees << 5 | o->realistic << 6 | o->alone << 7, 1);
    w(m, o->gravity, 2), w(m, o->grip, 2), w(m, o->seed, 4);
    for (c = 0; c < o->ncars; c++)
        ws(m, o->car[c].car, 12), w(m, o->car[c].paint, 1), w(m, o->grid[c], 1), w(m, o->gears_by_hand[c] | o->pedals_apart[c] << 1, 1), ws(m, o->name[c], LAN_NAME);
}
static void get_race(block *m, race_options *o)
{
    int c, bits, grids = 0;
    char name[12];
    memset(o, 0, sizeof *o);
    rs(m, o->track, 12, 1), rs(m, o->level, 12, 1), o->weather = within(m, 1, 0, 7), o->laps = within(m, 1, 1, 99), o->strength = within(m, 2, 0, 300);
    o->ncars = within(m, 1, 2, RACE_CARS), o->people = within(m, 1, 1, (1 << o->ncars) - 1), bits = (int)rd(m, 1);
    o->damage = bits & 1, o->items = bits >> 1 & 1, o->reversed = bits >> 2 & 1, o->mirrored = bits >> 3 & 1, o->nitro = bits >> 4 & 1, o->trees = bits >> 5 & 1;
    o->realistic = bits >> 6 & 1, o->alone = bits >> 7 & 1, o->gravity = within(m, 2, 0, 1000), o->grip = within(m, 2, 0, 1000), o->seed = rd(m, 4);
    for (c = 0; c < o->ncars; c++) {
        rs(m, name, 12, 1), snprintf(o->car[c].car, sizeof o->car[c].car, "%s", name), o->car[c].paint = within(m, 1, 0, 255);
        o->grid[c] = within(m, 1, 1, o->ncars), grids |= 1 << o->grid[c], bits = within(m, 1, 0, 3), o->gears_by_hand[c] = bits & 1, o->pedals_apart[c] = bits >> 1;
        rs(m, o->name[c], LAN_NAME, 0);
        if (!name[0])
            m->bad = 1;
    }
    if (grids != (2 << o->ncars) - 2)                    /* every place once */
        m->bad = 1;
}

/* ---- the host ---- */
static void empty_seat(int c, const char *why)
{
    if (g_lan.seat[c].here)
        log_line("lan: seat %d is free again, %s", c, why);
    memset(&g_lan.seat[c], 0, sizeof g_lan.seat[c]), memset(&g_peer[c], 0, sizeof g_peer[c]);
}

static int seat_of(const struct sockaddr_in *at, unsigned token)
{
    int c;
    for (c = 1; c < RACE_CARS; c++)
        if (g_lan.seat[c].here && g_peer[c].token == token && g_peer[c].at.sin_addr.s_addr == at->sin_addr.s_addr && g_peer[c].at.sin_port == at->sin_port)
            return c;
    return -1;
}

static void host_hears(block *m, int kind, unsigned token, const struct sockaddr_in *from, rollback *r)
{
    block a;
    int c, n;
    if (kind == M_LOOK) {
        for (c = n = 0; c < RACE_CARS; c++)
            n += g_lan.seat[c].here;
        begin(&a, M_HERE, token), w(&a, LAN_PROTO, 2), w(&a, RACE_SIM, 2), ws(&a, g_name, LAN_NAME);
        ws(&a, g_lan.choice.dir, 12), ws(&a, g_lan.choice.level, 12), w(&a, n, 1), w(&a, g_lan.phase != LAN_LOBBY, 1);
        post(&a, from);
        return;
    }
    if (kind == M_JOIN) {
        int proto = (int)rd(m, 2), sim = (int)rd(m, 2), why = 0;
        lan_seat s = {0};
        get_seat(m, &s);
        if (m->bad || m->at != m->n || !token || (c = seat_of(from, token)) > 0)
            return;                                      /* is in already: the lobby's messages tell it */
        for (c = 1; c < RACE_CARS && g_lan.seat[c].here; c++)
            ;
        why = proto != LAN_PROTO || sim != RACE_SIM ? NO_VERSION : g_lan.phase != LAN_LOBBY ? NO_RACING : c == RACE_CARS ? NO_FULL : 0;
        if (why) {
            begin(&a, M_NO, token), w(&a, (unsigned)why, 1), post(&a, from);
            return;
        }
        s.here = 1, s.ready = 0, g_lan.seat[c] = s;
        g_peer[c].at = *from, g_peer[c].token = token, g_peer[c].heard = g_now;
        log_line("lan: somebody takes seat %d", c);
        return;
    }
    if ((c = seat_of(from, token)) < 0)
        return;
    if (kind == M_LEAVE) {
        empty_seat(c, "left");
        return;
    }
    if (kind == M_ROLL) {
        if (r && g_lan.phase == LAN_RACING && roll_read(r, c, m->b + m->at, m->n - m->at))
            g_peer[c].heard = g_now;
        return;
    }
    if (kind == M_ME) {
        lan_seat s = {0};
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
    }
}

static void host_thinks(void)
{
    int c, n, all = 1;
    for (c = 1; c < RACE_CARS; c++)
        if (g_lan.seat[c].here) {
            g_lan.seat[c].silent = (int)(g_now - g_peer[c].heard);
            if (g_now - g_peer[c].heard > (g_lan.phase == LAN_LOBBY ? GONE_LOBBY : GONE_RACE))
                empty_seat(c, "silent");
        }
    if (g_lan.phase != LAN_LOADING)
        return;
    if (g_lan.seat[0].loaded == g_lan.round && !g_lan.seat[0].files.program) {
        strcpy(g_lan.who, g_lan.seat[0].name), g_lan.bad = "could not load the race|konnte das Rennen nicht laden";
        lan_over();
        return;
    }
    for (c = 0; c < RACE_CARS; c++) {
        const race_files *a = &g_lan.seat[0].files, *b = &g_lan.seat[c].files;
        if (!g_lan.seat[c].here || !(g_race.people >> c & 1))
            continue;
        if (g_lan.seat[c].loaded != g_lan.round) {
            all = 0;
            continue;
        }
        if ((b->program && !memcmp(a, b, sizeof *a)) || g_lan.seat[0].loaded != g_lan.round)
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

static void client_hears(block *m, int kind, const struct sockaddr_in *from, rollback *r)
{
    int c, n;
    if (kind == M_HERE && g_lan.phase == LAN_LOOKING) {
        lan_game g;
        g.proto = (int)rd(m, 2), g.sim = (int)rd(m, 2), rs(m, g.name, LAN_NAME, 0), rs(m, g.dir, 12, 1), rs(m, g.level, 12, 1);
        g.players = within(m, 1, 1, RACE_CARS), g.racing = within(m, 1, 0, 1);
        if (m->bad)
            return;
        for (n = 0; n < g_nfound; n++)
            if (g_found[n].at.sin_port == from->sin_port && (g_found[n].at.sin_addr.s_addr == from->sin_addr.s_addr || !strcmp(g_found[n].game.name, g.name)))
                break;                                   /* also when it answers from another of its networks */
        if (n == 16)
            return;
        if (n == g_nfound)
            g_nfound++, g_found[n].at = *from;
        g_found[n].game = g, g_found[n].heard = g_now;
        return;
    }
    if (from->sin_addr.s_addr != g_peer[0].at.sin_addr.s_addr || from->sin_port != g_peer[0].at.sin_port)
        return;
    if (kind == M_NO && g_lan.phase == LAN_JOINING) {
        n = within(m, 1, 1, 3);
        ended(n == NO_FULL ? "The game is full|Das Spiel ist voll" : n == NO_RACING ? "The race is on; try again later|Das Rennen l\xe4uft schon; versuche es sp\xe4ter"
              : "The host has another version of opeNice2|Der Veranstalter hat eine andere Version von opeNice2");
        return;
    }
    if (kind == M_LEAVE) {
        ended("The host has closed the game|Der Veranstalter hat das Spiel beendet");
        return;
    }
    if (kind == M_ROLL) {
        if (r && g_lan.phase == LAN_RACING && roll_read(r, 0, m->b + m->at, m->n - m->at))
            g_peer[0].heard = g_now;
        return;
    }
    if (kind == M_LOBBY) {
        static lan_seat s[RACE_CARS];
        race_options o;
        lan_choice ch;
        int phase = within(m, 1, LAN_LOBBY, LAN_RACING), me = within(m, 1, 1, RACE_CARS - 1), round = within(m, 2, 0, 0xffff), here = within(m, 1, 0, 255), silent = (int)rd(m, 1);
        memset(s, 0, sizeof s), memset(&o, 0, sizeof o);
        get_choice(m, &ch);
        for (c = 0; c < RACE_CARS; c++)
            if (here >> c & 1)
                get_seat(m, &s[c]), s[c].here = 1, s[c].silent = silent >> c & 1 ? 3 : 0;
        if (phase != LAN_LOBBY)
            get_race(m, &o);
        if (m->bad || m->at != m->n || !(here & 1) || !(here >> me & 1))
            return;
        g_peer[0].heard = g_now;
        if (g_lan.phase == LAN_JOINING)
            log_line("lan: in the lobby, seat %d", me);
        else
            s[g_lan.me] = g_lan.seat[g_lan.me];          /* about myself I know best */
        g_lan.me = me, g_lan.choice = ch;
        if (g_lan.phase == LAN_JOINING)
            s[me] = g_lan.seat[0];
        memcpy(g_lan.seat, s, sizeof s), g_lan.seat[me].here = 1;
        if (phase == LAN_LOADING && round != g_lan.round && g_lan.seat[me].loaded != round)
            g_race = o, g_lan.round = round, g_lan.phase = LAN_LOADING;
        else if (phase == LAN_RACING && round == g_lan.round && g_lan.seat[me].loaded == round)
            g_lan.phase = LAN_RACING;
        else if (phase == LAN_LOBBY || (g_lan.phase != LAN_LOADING && round != g_lan.round))
            g_lan.phase = LAN_LOBBY;
    }
}

/* ---- */
void lan_pump(double now, rollback *r)
{
    struct sockaddr_in from;
    block m;
    unsigned token;
    int c, n, kind, len, budget;
    g_now = now;
    if (g_lan.phase == LAN_OFF || g_sock == INVALID_SOCKET)
        return;
    for (budget = 2000; budget && g_sock != INVALID_SOCKET; budget--) {
        len = sizeof from;
        if ((n = recvfrom(g_sock, (char *)m.b, ROOM, 0, (struct sockaddr *)&from, &len)) == SOCKET_ERROR) {
            if (WSAGetLastError() == WSAEWOULDBLOCK)
                break;
            continue;                                    /* too long, or nobody there */
        }
        if (n < HEAD || memcmp(m.b, "N2L1", 4) || !home_address(&from))
            continue;
        m.n = n, m.at = 4, m.bad = 0, kind = (int)rd(&m, 1), token = rd(&m, 4);
        if (g_lan.host)
            host_hears(&m, kind, token, &from, r);
        else if (token == g_peer[0].token || kind == M_HERE)
            client_hears(&m, kind, &from, r);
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
        int here = 0, silent = 0;
        host_thinks();
        for (c = 0; c < RACE_CARS; c++)
            here |= g_lan.seat[c].here << c, silent |= (g_lan.seat[c].here && g_lan.seat[c].silent > 1) << c;
        for (n = 1; n < RACE_CARS; n++)
            if (g_lan.seat[n].here) {
                begin(&m, M_LOBBY, g_peer[n].token), w(&m, g_lan.phase, 1), w(&m, n, 1), w(&m, g_lan.round, 2), w(&m, here, 1), w(&m, silent, 1);
                put_choice(&m, &g_lan.choice);
                for (c = 0; c < RACE_CARS; c++)
                    if (g_lan.seat[c].here)
                        put_seat(&m, &g_lan.seat[c]);
                if (g_lan.phase != LAN_LOBBY)
                    put_race(&m, &g_race);
                post(&m, &g_peer[n].at);
            }
        return;
    }
    if (g_lan.phase == LAN_JOINING) {
        begin(&m, M_JOIN, g_peer[0].token), w(&m, LAN_PROTO, 2), w(&m, RACE_SIM, 2), put_seat(&m, &g_lan.seat[0]), post(&m, &g_peer[0].at);
        if (now - g_peer[0].heard > 5)
            ended("The host does not answer|Der Veranstalter antwortet nicht");
        return;
    }
    begin(&m, M_ME, g_peer[0].token), put_seat(&m, &g_lan.seat[g_lan.me]);
    w(&m, g_lan.seat[g_lan.me].files.program, 4), w(&m, g_lan.seat[g_lan.me].files.track, 4), w(&m, g_lan.seat[g_lan.me].files.types, 4);
    for (c = 0; c < RACE_CARS; c++)
        w(&m, g_lan.seat[g_lan.me].files.car[c], 4);
    post(&m, &g_peer[0].at);
    g_lan.seat[0].silent = (int)(now - g_peer[0].heard);
    if (now - g_peer[0].heard > (g_lan.phase == LAN_LOADING ? GONE_RACE : GONE_LOBBY))
        ended("The host does not answer any more|Der Veranstalter antwortet nicht mehr");
}

void lan_post(rollback *r)
{
    block m;
    int c;
    if (g_lan.phase != LAN_RACING)
        return;
    for (c = g_lan.host; c < (g_lan.host ? RACE_CARS : 1); c++)
        if (!g_lan.host || g_lan.seat[c].here) {
            begin(&m, M_ROLL, g_peer[c].token);
            m.n += roll_write(r, c, m.b + m.n);
            if (m.n > HEAD)
                post(&m, &g_peer[c].at);
        }
}

static void fresh(int phase, int host, const char *name)
{
    lan_seat mine = g_lan.seat[g_lan.me];
    memset(&g_lan, 0, sizeof g_lan), memset(g_peer, 0, sizeof g_peer);
    g_lan.phase = phase, g_lan.host = host, g_next = 0;
    g_lan.seat[0] = mine, g_lan.seat[0].ready = g_lan.seat[0].loaded = 0, memset(&g_lan.seat[0].files, 0, sizeof g_lan.seat[0].files);
    if (name)
        snprintf(g_name, sizeof g_name, "%.*s", LAN_NAME - 1, name[0] ? name : "?"), strcpy(g_lan.seat[0].name, g_name);
}

int lan_look(void)
{
    lan_leave();
    if (!open_socket(0))
        return 0;
    fresh(LAN_LOOKING, 0, NULL), g_nfound = 0;
    return 1;
}

int lan_games(lan_game *out, int most)
{
    int n;
    for (n = 0; n < g_nfound && n < most; n++)
        out[n] = g_found[n].game;
    return n;
}

int lan_open(const char *name)
{
    lan_leave();
    if (!open_socket(1))
        return 0;
    fresh(LAN_LOBBY, 1, name), g_lan.seat[0].here = 1;
    log_line("lan: game opened");
    return 1;
}

int lan_join(int game, const char *name)
{
    struct sockaddr_in at;
    if (g_lan.phase != LAN_LOOKING || game < 0 || game >= g_nfound)
        return 0;
    at = g_found[game].at;
    fresh(LAN_JOINING, 0, name);
    g_peer[0].at = at, g_peer[0].heard = g_now;
    do
        g_peer[0].token = chance();
    while (!g_peer[0].token);
    return 1;
}

void lan_leave(void)
{
    block m;
    int c, k;
    for (k = 0; k < 3 && g_lan.phase >= LAN_JOINING; k++)          /* only a courtesy: silence is noticed, too */
        for (c = g_lan.host; c < (g_lan.host ? RACE_CARS : 1); c++)
            if (g_peer[c].token)
                begin(&m, M_LEAVE, g_peer[c].token), post(&m, &g_peer[c].at);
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
        if (g_lan.seat[c].here && (g_lan.seat[c].missing || (c && !g_lan.seat[c].ready)))
            return 0;
    g_race = *o, g_race.people = 0, g_lan.bad = NULL;
    for (c = 0; c < RACE_CARS; c++)
        g_race.people |= g_lan.seat[c].here << c;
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
