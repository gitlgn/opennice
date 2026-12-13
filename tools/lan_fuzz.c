/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - attacks on the multiplayer's messages. Two computers in one program: this file is compiled once for each
 * side (SIDE a, b) with the real lan.c, rollback.c and seal.c, once as the program around them (no SIDE). The network is
 * made up, the engine too (empty functions). Run with tools\lan_fuzz.cmd, which builds it with the address sanitizer.
 *   lan_fuzz [rounds] [seed] */
#define _CRT_SECURE_NO_WARNINGS
#ifdef SIDE
#define CAT2(a, b) a##_##b
#define CAT(a, b) CAT2(a, b)
#define N(x) CAT(SIDE, x)
#define g_lan N(g_lan)
#define lan_cut N(lan_cut)
#define lan_look N(lan_look)
#define lan_games N(lan_games)
#define lan_open N(lan_open)
#define lan_join N(lan_join)
#define lan_leave N(lan_leave)
#define lan_remove N(lan_remove)
#define lan_pump N(lan_pump)
#define lan_post N(lan_post)
#define lan_start N(lan_start)
#define lan_race N(lan_race)
#define lan_loaded N(lan_loaded)
#define lan_over N(lan_over)
#define lan_score N(lan_score)
#define lan_yield N(lan_yield)
#define roll_dump N(roll_dump)
#define roll_spoil N(roll_spoil)
#define roll_open N(roll_open)
#define roll_close N(roll_close)
#define roll_tick N(roll_tick)
#define roll_write N(roll_write)
#define roll_read N(roll_read)
#define roll_look N(roll_look)
#define roll_history N(roll_history)
#define roll_return N(roll_return)
#define roll_lead N(roll_lead)
#define roll_follow N(roll_follow)
#define roll_sum N(roll_sum)
#define roll_decided N(roll_decided)
#define seal_begin N(seal_begin)
#define seal_end N(seal_end)
#define seal_own N(seal_own)
#define seal_random N(seal_random)
#define seal_password N(seal_password)
#define seal_meet N(seal_meet)
#define seal_part N(seal_part)
#define seal_close N(seal_close)
#define seal_open N(seal_open)
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
int net_send(const char *side, const char *b, int n);
int net_get(const char *side, char *b, int room, struct sockaddr_in *from);
void net_spoil(const char *side, unsigned char *b, int head, int *n, int room);
#define TEXT2(x) #x
#define TEXT1(x) TEXT2(x)
#define ME TEXT1(SIDE)
#define sendto(s, b, n, f, to, l) net_send(ME, b, n)
#define recvfrom(s, b, n, f, from, l) net_get(ME, b, n, (struct sockaddr_in *)(from))
#define socket(a, b, c) ((SOCKET)1)
#define bind(a, b, c) 0
#define closesocket(a) 0
#define ioctlsocket(a, b, c) 0
#define setsockopt(a, b, c, d, e) 0
#define WSAIoctl(a, b, c, d, e, f, g, h, i) 0
#define WSAStartup(a, b) 0
#undef WSAGetLastError
#define WSAGetLastError() WSAEWOULDBLOCK
#define GetAdaptersInfo(a, b) 1
#include "../game/seal.c"
static int close_spoiled(seal_link *l, unsigned char *b, int head, int n, int room)      /* somebody who is in, but means harm */
{
    net_spoil(ME, b, head, &n, room - SEAL_TAG);
    return seal_close(l, b, head, n, room);
}
#undef far
#undef FAR
#include "../game/rollback.c"
#undef FAR
#define FAR
#define seal_close_real seal_close
#undef seal_close
#define seal_close(l, b, h, n, r) close_spoiled(l, b, h, n, r)
#define ready lan_ready_unused
#include "../game/lan.c"
#else

#include <winsock2.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../game/lan.h"
#include "../game/seal.h"
#define SIDE_NAMES(s) \
    extern lan_state s##_g_lan; int s##_lan_look(void), s##_lan_games(lan_game *, int), s##_lan_open(const char *, const char *), s##_lan_join(int, const char *, const char *); \
    void s##_lan_leave(void), s##_lan_pump(double, rollback *), s##_lan_post(rollback *), s##_lan_loaded(const char *), s##_lan_over(void), s##_lan_remove(int), s##_lan_yield(void); \
    int s##_lan_start(const race_options *); const race_options *s##_lan_race(void); rollback *s##_roll_open(int, int, int, int); void s##_roll_close(rollback *); \
    int s##_roll_tick(rollback *, const race_input *); void s##_roll_look(const rollback *, roll_state *); \
    int s##_seal_begin(void), s##_seal_meet(seal_link *, const unsigned char *), s##_seal_close(seal_link *, unsigned char *, int, int, int), s##_seal_open(seal_link *, unsigned char *, int, int); \
    int s##_seal_password(const char *, const unsigned char *); const unsigned char *s##_seal_own(void);
SIDE_NAMES(a)
SIDE_NAMES(b)

/* ---- the engine: nothing ---- */
struct race_kept { int n; };
race_hand race_to_hand(const race_input *in) { race_hand h = {0}; h.keys = (unsigned short)(in->keys & 0x3ff), h.steer = (signed char)(in->steer * 127); return h; }
int race_step_all(const race_hand in[RACE_CARS], int people) { (void)in, (void)people; return 1; }
race_kept *race_keep(race_kept *k) { return k ? k : calloc(1, sizeof *k); }
void race_back(const race_kept *k) { (void)k; }
void race_forget(race_kept *k) { free(k); }
unsigned race_sum(int all) { return (unsigned)all + 7; }
void race_loaded(race_files *f) { memset(f, 1, sizeof *f); }
void race_heard(int step) { (void)step; }
void race_mute(int on) { (void)on; }
void race_watch(int c) { (void)c; }
int race_dump(const char *f) { (void)f; return 1; }
const char *race_error(void) { return NULL; }
void log_line(const char *f, ...) { (void)f; }

/* ---- the network ---- */
typedef struct { int n; char b[1500]; } letter;
static letter g_box[2][512];                             /* to a, to b */
static int g_first[2], g_count[2], g_harm, g_raw, g_sent, g_hit;
static letter g_last[2][8];                              /* what each side sent, for repeats */
static unsigned g_dice = 1;
static unsigned dice(void) { g_dice ^= g_dice << 13, g_dice ^= g_dice >> 17, g_dice ^= g_dice << 5; return g_dice; }

static void put(int to, const char *b, int n)
{
    letter *l;
    if (g_count[to] == 512)
        return;
    l = &g_box[to][(g_first[to] + g_count[to]++) % 512], l->n = n, memcpy(l->b, b, (size_t)n);
}
int net_send(const char *side, const char *b, int n)
{
    int to = side[0] == 'a', k = (int)(dice() % 8);
    g_sent++;
    put(to, b, n), g_last[to][k].n = n, memcpy(g_last[to][k].b, b, (size_t)n);
    if (g_raw && dice() % 4 == 0) {                      /* somebody outside: changed, cut, repeated, made up */
        letter l = g_last[to][dice() % 8];
        int i, kind = (int)(dice() % 4);
        if (kind == 3)
            for (l.n = (int)(dice() % 1400), i = dice() % 2 ? 5 : 0; i < l.n; i++)
                l.b[i] = (char)dice();
        for (i = (int)(dice() % 5); kind != 2 && i && l.n; i--)
            l.b[dice() % (unsigned)l.n] = (char)dice();
        if (kind == 1)
            l.n = (int)(dice() % (unsigned)(l.n + 1));
        put(to, l.b, l.n);
    }
    return n;
}
int net_get(const char *side, char *b, int room, struct sockaddr_in *from)
{
    int me = side[0] == 'b';
    letter *l = &g_box[me][g_first[me] % 512];
    char *exact;
    if (!g_count[me])
        return SOCKET_ERROR;
    g_first[me] = (g_first[me] + 1) % 512, g_count[me]--;
    memset(from, 0, sizeof *from), from->sin_family = AF_INET, from->sin_addr.s_addr = htonl(me ? 0x0a000001 : 0x0a000002), from->sin_port = htons(me ? 52098 : 5000);
    if (l->n > room)
        return SOCKET_ERROR;
    if ((exact = malloc((size_t)l->n + 1)) != NULL)      /* (the sanitizer sees reads behind it only in copies) */
        memcpy(exact, l->b, (size_t)l->n), memcpy(b, exact, (size_t)l->n), free(exact);
    return l->n;
}
void net_spoil(const char *side, unsigned char *b, int head, int *n, int room)
{
    int i;
    (void)side;
    if (!g_harm || dice() % 100 >= (unsigned)g_harm)
        return;
    g_hit++;
    switch (dice() % 6) {
    case 0: if (*n > head) *n = head + (int)(dice() % (unsigned)(*n - head + 1)); return;
    case 1: for (i = (int)(dice() % 60); i && *n < room; i--) b[(*n)++] = (unsigned char)dice(); return;
    case 2: if (*n > head) b[4] = (unsigned char)(1 + dice() % 13); return;       /* another kind of message */
    case 3: for (i = head; i < *n; i++) if (dice() % 20 == 0) b[i] = dice() % 2 ? 255 : 0; return;
    default:
        for (i = 1 + (int)(dice() % 6); i && *n > head; i--)
            b[head + dice() % (unsigned)(*n - head)] = (unsigned char)dice();
    }
}

static int g_bad;
static int says(const char *what) { return b_g_lan.bad && strstr(b_g_lan.bad, what); }
static void expect(int fine, const char *what) { printf("%-70s %s\n", what, fine ? "ok" : "WRONG"), g_bad |= !fine; }

static double g_t = 1;
static rollback *g_ra, *g_rb;
static void pass(double s)                               /* both programs run */
{
    for (; s > 0; s -= 1 / 60.0, g_t += 1 / 60.0) {
        race_input in = {0};
        a_lan_pump(g_t, g_ra), b_lan_pump(g_t, g_rb);
        if (a_g_lan.phase != LAN_RACING && a_g_lan.phase != LAN_LOADING && g_ra)
            a_roll_close(g_ra), g_ra = NULL;
        if (b_g_lan.phase != LAN_RACING && b_g_lan.phase != LAN_LOADING && g_rb)
            b_roll_close(g_rb), g_rb = NULL;
        if (a_g_lan.phase == LAN_LOADING && !g_ra) {
            const race_options *o = a_lan_race();
            g_ra = a_roll_open(a_g_lan.host, o->seat, o->people, 15), a_lan_loaded(NULL);
        }
        if (b_g_lan.phase == LAN_LOADING && !g_rb) {
            const race_options *o = b_lan_race();
            g_rb = b_roll_open(b_g_lan.host, o->seat, o->people, 15), b_lan_loaded(NULL);
        }
        in.keys = dice() & 0x3ff, in.steer = (float)(dice() % 200) / 100 - 1;
        if (g_ra && a_g_lan.phase == LAN_RACING)
            a_roll_tick(g_ra, &in), a_lan_post(g_ra);
        if (g_rb && b_g_lan.phase == LAN_RACING)
            b_roll_tick(g_rb, &in), b_lan_post(g_rb);
    }
}
static void both_out(void)
{
    g_harm = g_raw = 0;
    b_lan_leave(), a_lan_leave(), pass(0.2);
    if (g_ra) a_roll_close(g_ra);
    if (g_rb) b_roll_close(g_rb);
    g_ra = g_rb = NULL, g_count[0] = g_count[1] = 0;
}
static int meet(const char *word, const char *typed)
{
    lan_game g;
    strcpy(a_g_lan.seat[0].car, "car1"), strcpy(b_g_lan.seat[0].car, "car2");
    if (!a_lan_open("Annabell", word))
        return 0;
    strcpy(a_g_lan.choice.dir, "Egypt"), strcpy(a_g_lan.choice.level, "Egypt1"), a_g_lan.choice.laps = 3;
    b_lan_look(), pass(1.2);
    return b_lan_games(&g, 1) == 1 && b_lan_join(0, "Bartholomew", typed);
}
static int race(void)
{
    race_options o = {0};
    int c;
    strcpy(o.track, "Egypt"), strcpy(o.level, "Egypt1"), o.laps = 3, o.strength = 80, o.ncars = 4;
    for (c = 0; c < 4; c++)
        sprintf(o.car[c].car, "car%d", c), o.grid[c] = c + 1, strcpy(o.name[c], c ? "Bartholomew" : "Annabell");
    b_g_lan.seat[b_g_lan.me].ready = 1, pass(0.5);
    return a_lan_start(&o);
}
static int readable(const char *what)                    /* is it in any message that went over the line? */
{
    int s, k, i;
    for (s = 0; s < 2; s++)
        for (k = 0; k < 512; k++)
            for (i = 0; i + (int)strlen(what) <= g_box[s][k].n; i++)
                if (!memcmp(g_box[s][k].b + i, what, strlen(what)))
                    return 1;
    return 0;
}

static void seals(void)
{
    static const unsigned char salt[SEAL_SALT] = {1, 2, 3};
    unsigned char pub[SEAL_PUB], one[200], two[200], kept[200];
    seal_link x, y, z;
    int n, i, wrong = 0;
    a_seal_begin(), b_seal_begin(), a_seal_password("kaktus", salt), b_seal_password("kaktus", salt);
    expect(a_seal_meet(&x, b_seal_own()) && b_seal_meet(&y, a_seal_own()), "two computers find common keys");
    memset(one, 7, sizeof one), n = a_seal_close(&x, one, 17, 100, 200), memcpy(kept, one, 200);
    expect(n == 116 && memcmp(one + 17, one + 18, 60), "the text is not readable");
    for (i = 0; i < n * 8; i++) {
        memcpy(two, kept, 200), two[i / 8] ^= 1 << i % 8;
        wrong += b_seal_open(&y, two, 17, n) != 0;
    }
    expect(!wrong, "every single changed bit is noticed");
    memcpy(two, kept, 200);
    expect(b_seal_open(&y, two, 17, n) == 100 && two[50] == 7, "the true one can be read");
    memcpy(two, kept, 200);
    expect(!b_seal_open(&y, two, 17, n), "but not a second time");
    memcpy(two, kept, 200);
    expect(!a_seal_open(&x, two, 17, n), "nor by the sender (held up like a mirror)");
    b_seal_password("Kaktus", salt), b_seal_meet(&z, a_seal_own()), memset(one, 7, sizeof one), n = a_seal_close(&x, one, 17, 100, 200);
    expect(!b_seal_open(&z, one, 17, n), "with another password nothing opens");
    memcpy(pub, b_seal_own(), SEAL_PUB), pub[40] ^= 1;
    expect(!a_seal_meet(&z, pub), "a point that is not on the curve is refused");
    memset(pub, 0, SEAL_PUB);
    expect(!a_seal_meet(&z, pub), "zero is refused");
    expect(!a_seal_meet(&z, a_seal_own()), "the own key is refused");
}

static void doors(void)
{
    lan_game g;
    int i;
    expect(meet("kaktus", "kaktus") && (pass(1), b_g_lan.phase == LAN_LOBBY && a_g_lan.seat[1].here), "right password: in");
    pass(1);
    expect(!readable("Bartholomew"), "the guest's name never goes over the line");
    expect(race() && (pass(3), a_g_lan.phase == LAN_RACING && b_g_lan.phase == LAN_RACING), "the race runs");
    both_out();
    expect(!meet("kaktus", "") && b_g_lan.bad, "no password: told to type one");
    both_out();
    meet("kaktus", "rose"), pass(1);
    expect(b_g_lan.phase == LAN_OFF && says("Wrong password") && !a_g_lan.seat[1].here, "wrong password: refused");
    for (i = 0; i < 5; i++)
        b_lan_look(), pass(1.2), b_lan_games(&g, 1), b_lan_join(0, "x", "rose"), pass(1);
    expect(says("Too many"), "after five of them the address waits");
    b_lan_look(), pass(1.2), b_lan_games(&g, 1), b_lan_join(0, "x", "kaktus"), pass(1);
    expect(b_g_lan.phase == LAN_OFF, "even with the right one");
    g_t += 31, b_lan_look(), pass(1.2), b_lan_games(&g, 1), b_lan_join(0, "x", "kaktus"), pass(1);
    expect(b_g_lan.phase == LAN_LOBBY, "until half a minute is over");
    a_lan_remove(1), pass(1);
    expect(b_g_lan.phase == LAN_OFF && says("removed") && !a_g_lan.seat[1].here, "removed by the host");
    b_lan_look(), pass(1.2), b_lan_games(&g, 1), b_lan_join(0, "x", "kaktus"), pass(1);
    expect(b_g_lan.phase == LAN_OFF, "and not let in again");
    both_out();
}

int main(int n, char **arg)
{
    int rounds = n > 1 ? atoi(arg[1]) : 300, i, raced = 0, lobby = 0, stood = 0;
    g_dice = n > 2 ? (unsigned)atoi(arg[2]) | 1 : 12345;
    setvbuf(stdout, NULL, _IONBF, 0);
    seals(), doors();
    for (i = 0; i < rounds; i++) {                       /* 1 of 3: only from outside; that must not disturb anything */
        int outside = i % 3 == 0;
        if (!meet("", ""))
            continue;
        if (outside)
            g_raw = 1;
        pass(0.5), lobby += b_g_lan.phase == LAN_LOBBY;
        if (!outside && i % 3 == 1)
            g_harm = 20;
        race(), pass(0.5);
        if (!outside)
            g_harm = 5 + (int)(dice() % 60), g_raw = 1;
        raced += a_g_lan.phase == LAN_RACING;
        pass(1 + dice() % 6);
        if (dice() % 4 == 0)
            a_lan_yield();
        else if (dice() % 4 == 0)
            a_lan_leave();
        else if (outside)
            stood += a_g_lan.phase == LAN_RACING && b_g_lan.phase == LAN_RACING ? 1 : (printf("round %d: phases %d %d\n", i, a_g_lan.phase, b_g_lan.phase), g_bad = 1, 0);
        pass(1 + dice() % 4);
        both_out();
    }
    printf("%d games, %d in the lobby, %d raced, %d disturbed only from outside went on; %d messages, %d with harmful contents\n", rounds, lobby, raced, stood, g_sent, g_hit);
    printf(g_bad ? "NOT all as it should be\n" : "all as it should be\n");
    return g_bad;
}
#endif
