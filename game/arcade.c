/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - open reimplementation of N.I.C.E. 2 */
#define _CRT_SECURE_NO_WARNINGS
#include "arcade.h"
#include "menu.h"
#include "race.h"
#include "cheat.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

arcade_game g_arc;
arcade_score g_fame[10];
arcade_driver g_table_after[8];
static char g_file[300], g_game[260];

static int least(const int *count, int n)                /* 0x4076a0: one of the rarest, by lot */
{
    int i, min = count[0], found = 0, pick;
    for (i = 1; i < n; i++)
        min = count[i] < min ? count[i] : min;
    for (i = 0; i < n; i++)
        found += count[i] == min;
    for (pick = rand() % found, i = 0; i < n; i++)
        if (count[i] == min && pick-- == 0)
            return i;
    return 0;
}

typedef struct { int key, id; } item;
static void sort(item *a, int n)                         /* 0x413a70: the greatest first; the way it treats equal ones matters */
{
    int i, k;
    for (i = 1; i < n; i++) {
        item x = a[i];
        if (a[i - 1].key >= x.key)
            continue;
        for (k = i; k > 0 && a[k - 1].key <= x.key; k--)
            a[k] = a[k - 1];
        a[k] = x;
    }
}

/* ---- file ---- */
static void save(void)
{
    char part[310];
    FILE *f;
    int i;
    if (!g_file[0])
        return;
    snprintf(part, sizeof part, "%s.new", g_file);
    if ((f = fopen(part, "w")) == NULL)
        return;
    fprintf(f, "G;%d;%d;%d;%d;%d;%d;%d;%s\n", g_arc.on, g_arc.per, g_arc.next, g_arc.kind, g_arc.tops, g_arc.level, g_arc.score, g_arc.name);
    for (i = 0; i < 8; i++)
        fprintf(f, "D;%d;%d;%d;%s\n", g_arc.driver[i].points, g_arc.driver[i].standing, g_arc.driver[i].grid, g_arc.driver[i].name);
    for (i = 0; i < g_arc.nplan; i++)
        fprintf(f, "R;%s;%s;%d;%d\n", g_arc.plan[i].dir, g_arc.plan[i].level, g_arc.plan[i].weather, g_arc.plan[i].done);
    for (i = 0; i < g_arc.ncars; i++)
        fprintf(f, "C;%s;%d;%d;%d\n", g_arc.car[i].car, g_arc.car[i].klass, g_arc.car[i].need, g_arc.car[i].open);
    for (i = 0; i < 10; i++)
        fprintf(f, "H;%d;%s\n", g_fame[i].score, g_fame[i].name);
    i = ferror(f);
    if (fclose(f) || i)
        return;
    remove(g_file);
    rename(part, g_file);
}

static int sane(const arcade_game *a, int drivers)       /* a damaged file must not get into a race */
{
    int i, k, open = 0, left = 0, done = 0;
    if (drivers != 8 || a->per < 3 || a->per > 24 || a->nplan != 4 * a->per || a->next < 0 || a->next >= a->nplan || a->ncars < 1 || a->level < 0 || a->level > 3
        || (a->kind & ~1) || a->next / a->per != a->level)
        return 0;
    for (i = 0; i < 8; i++) {
        if (a->driver[i].grid < 1 || a->driver[i].grid > 8)
            return 0;
        for (k = 0; k < i; k++)
            if (a->driver[k].grid == a->driver[i].grid)
                return 0;
    }
    for (i = 0; i < a->nplan; i++) {
        for (k = 0; k < g_nlevels && (strcmp(g_levels[k].dir, a->plan[i].dir) || strcmp(g_levels[k].level, a->plan[i].level)); k++)
            ;
        if (k == g_nlevels || a->plan[i].weather < 0 || a->plan[i].weather > 6)
            return 0;
        done += a->plan[i].done == 1, left += a->plan[i].done == 0;
    }
    for (i = 0; i < a->ncars; i++)
        open += a->car[i].open != 0;
    return open && done == a->next && done + left == a->nplan;
}

void arcade_keep(void) { save(); }
void arcade_load(const char *file, const char *game_dir)
{
    char line[200];
    FILE *f;
    arcade_game a = {0};
    int drivers = 0, fame = 0, i;
    snprintf(g_file, sizeof g_file, "%s", file), snprintf(g_game, sizeof g_game, "%s", game_dir);
    for (i = 0; i < 10; i++)
        race_fame(game_dir, i, g_fame[i].name, sizeof g_fame[i].name, &g_fame[i].score);
    g_arc.per = 6;                                       /* 0x40772e */
    g_arc.kind = 1;
    if (!file[0] || (f = fopen(file, "r")) == NULL)
        return;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (*line == 'G')
            sscanf(line, "G;%d;%d;%d;%d;%d;%d;%d;%19[^;]", &a.on, &a.per, &a.next, &a.kind, &a.tops, &a.level, &a.score, a.name);
        else if (*line == 'D' && drivers < 8) {
            arcade_driver *d = &a.driver[drivers++];
            sscanf(line, "D;%d;%d;%d;%19[^;]", &d->points, &d->standing, &d->grid, d->name);
        } else if (*line == 'R' && a.nplan < 96) {
            arcade_race *r = &a.plan[a.nplan++];
            sscanf(line, "R;%23[^;];%23[^;];%d;%d", r->dir, r->level, &r->weather, &r->done);
        } else if (*line == 'C' && a.ncars < 64) {
            arcade_car *c = &a.car[a.ncars++];
            sscanf(line, "C;%31[^;];%d;%d;%d", c->car, &c->klass, &c->need, &c->open);
        } else if (*line == 'H' && fame < 10) {
            arcade_score s = {0};
            if (sscanf(line, "H;%d;%19[^;]", &s.score, s.name) >= 1)
                g_fame[fame++] = s;
        }
    }
    fclose(f);
    snprintf(g_arc.name, sizeof g_arc.name, "%s", a.name);
    if (a.per >= 3 && a.per <= 24)
        g_arc.per = a.per;
    g_arc.kind = a.kind != 0;
    if (a.on && sane(&a, drivers))
        g_arc = a;
}

/* ---- a new game ---- */
static void plan(void)                                   /* 0x407310: every place and track about as often as the others */
{
    static const int sky[14] = {0, 0, 0, 0, 0, 0, 0, 0, 6, 1, 2, 4, 5, 3};       /* 0x46b448; mostly day, snow last */
    static const char *const warm[] = {"Austral", "Egypt", "Hawaii", "Arizona", "AustKang"};
    int used[256] = {0}, skies[14] = {0}, i, k;
    for (i = 0; i < g_arc.nplan; i++) {
        int first[64], count[64], n = 0, at, len, hot = 0;
        arcade_race *r = &g_arc.plan[i];
        for (k = 0; k < g_nlevels - g_nhidden && k < 256; k++) {     /* places are groups of tracks; the races driven there */
            if (!k || strcmp(g_levels[k].dir, g_levels[k - 1].dir)) {
                if (n == 64)
                    break;
                first[n] = k, count[n++] = 0;
            }
            count[n - 1] += used[k];
        }
        at = least(count, n);
        len = (at + 1 < n ? first[at + 1] : k) - first[at];
        k = first[at] + least(used + first[at], len), used[k]++;
        snprintf(r->dir, sizeof r->dir, "%s", g_levels[k].dir), snprintf(r->level, sizeof r->level, "%s", g_levels[k].level);
        for (k = 0; k < 5; k++)
            hot |= !_stricmp(r->dir, warm[k]);
        k = least(skies, hot ? 13 : 14), skies[k]++;
        r->weather = sky[k], r->done = 0;
    }
}

static void win_cars(void)                               /* 0x406e70: which car after how many good races */
{
    static item list[16][64];
    item order[16];
    int count[16] = {0}, taken[16] = {0}, n = 0, all = 0, i, k, at = 0;
    for (i = 0; i < g_ncars; i++) {
        int c = g_cars[i].klass, power = 0;
        if (c < 0 || c > 15 || count[c] == 64 || all == 64 || !race_power(g_game, g_cars[i].dir, &power) || g_cars[i].demo || cheat_is_car(g_cars[i].dir))
            continue;
        list[c][count[c]].key = -power, list[c][count[c]++].id = i, all++;       /* the weakest first */
    }
    for (k = 0; k < 16; k++)
        if (count[k])
            sort(list[k], count[k]), order[n].key = count[k], order[n++].id = k;
    sort(order, n);                                      /* the class with most cars first, then in turn */
    for (i = 0; i < all; i++) {
        arcade_car *c = &g_arc.car[i];
        float x = (float)i / (float)all;
        while (taken[k = order[at].id] == count[k])
            at = (at + 1) % n;
        at = (at + 1) % n;
        snprintf(c->car, sizeof c->car, "%s", g_cars[list[k][taken[k]++].id].dir);
        x *= x;
        c->klass = k, c->need = (int)(x * g_arc.nplan / (2 * (1 - x) + x)), c->open = c->need == 0;
    }
    g_arc.ncars = all;
}

void arcade_extra(void)                                  /* won together with the next stronger car of the class */
{
    int i, k, at, like, mine, power;
    for (i = 0; i < g_ncars; i++) {
        if (!g_cars[i].demo)
            continue;
        for (k = 0; k < g_arc.ncars && _stricmp(g_arc.car[k].car, g_cars[i].dir); k++)
            ;
        if (k < g_arc.ncars || k == 64 || !race_power(g_game, g_cars[i].dir, &mine))
            continue;
        for (at = like = -1, k = 0; k < g_arc.ncars && at < 0; k++)
            if (g_arc.car[k].klass == g_cars[i].klass) {
                like = k;
                if (race_power(g_game, g_arc.car[k].car, &power) && power > mine)
                    at = k;
            }
        if (like < 0)
            continue;
        at = at < 0 ? like + 1 : at;
        power = g_arc.car[like].need;
        memmove(g_arc.car + at + 1, g_arc.car + at, sizeof *g_arc.car * (size_t)(g_arc.ncars++ - at));
        memset(&g_arc.car[at], 0, sizeof *g_arc.car);
        snprintf(g_arc.car[at].car, sizeof g_arc.car[at].car, "%s", g_cars[i].dir);
        g_arc.car[at].klass = g_cars[i].klass, g_arc.car[at].need = power, g_arc.car[at].open = power <= g_arc.tops;
        save();
    }
}

const char *arcade_new(void)
{
    int i;
    if (!g_nlevels || !g_ncars)
        return "no tracks or cars found";
    g_arc.on = 0, g_arc.next = g_arc.tops = g_arc.level = g_arc.score = 0;
    g_arc.per = g_arc.per < 3 ? 3 : g_arc.per > 24 ? 24 : g_arc.per;
    g_arc.nplan = 4 * g_arc.per;
    memset(g_arc.driver, 0, sizeof g_arc.driver);
    for (i = 0; i < 8; i++)
        g_arc.driver[i].grid = i + 1, g_arc.driver[i].standing = 8;
    plan();
    win_cars();
    if (!g_arc.ncars)
        return "the cars' data cannot be read";
    g_arc.on = 1;
    arcade_extra();
    save();
    return NULL;
}

/* ---- races ---- */
int arcade_open(int race[3])                             /* 0x4051a6 */
{
    int i, n = 0;
    for (i = 0; i < g_arc.nplan && n < 3; i++)
        if (!g_arc.plan[i].done)
            race[n++] = i;
    return n;
}

int arcade_strength(int wish)                            /* 0x4051f0 */
{
    static const int lowest[4] = {40, 60, 80, 90};
    int low = lowest[g_arc.level & 3];
    return wish > 100 ? 100 : wish < low ? low : wish;
}

void arcade_field(int car, int paint, int cars[8], int paints[8])        /* 0x405d70 */
{
    int near_by[64], n = 0, at = 0, from, to, used[64] = {0}, paint_used[8] = {0}, i, k;
    for (i = 0; i < g_arc.ncars; i++)                    /* the cars of the class won so far, weakest first */
        if (g_arc.car[i].open && g_arc.car[i].klass == g_cars[car].klass)
            for (k = 0; k < g_ncars; k++)
                if (!_stricmp(g_cars[k].dir, g_arc.car[i].car)) {
                    at = k == car ? n : at;
                    near_by[n++] = k;
                    break;
                }
    from = at > 2 ? at - 2 : 0, to = at + 2 < n ? at + 2 : n - 1;
    cars[0] = car, paints[0] = paint, paint_used[paint & 7] = 1;
    if (n)
        used[at - from] = 1;
    for (i = 1; i < 8; i++) {
        cars[i] = car;
        if (g_arc.kind && n)
            k = least(used, to - from + 1), used[k]++, cars[i] = near_by[from + k];
        k = least(paint_used, 8), paint_used[k]++;
        paints[i] = k < menu_paints(cars[i]) ? k : menu_paints(cars[i]) - 1;
    }
}

static void rank(void)                                   /* 0x408de5: equal points: the player first */
{
    item a[8];
    int i;
    for (i = 0; i < 8; i++)
        a[i].key = 2 * g_arc.driver[i].points + !i, a[i].id = i;
    sort(a, 8);
    for (i = 0; i < 8; i++)
        g_arc.driver[a[i].id].standing = i + 1;
}

static void hall_of_fame(void)                           /* 0x4090e0 */
{
    int i, k;
    for (i = 0; i < 10 && g_fame[i].score >= g_arc.score; i++)
        ;
    if (i == 10)
        return;
    for (k = 9; k > i; k--)
        g_fame[k] = g_fame[k - 1];
    snprintf(g_fame[i].name, sizeof g_fame[i].name, "%s", g_arc.name), g_fame[i].score = g_arc.score;
}

int arcade_done(int race, const int place[8], const char *const name[8], int *fresh, int *nfresh)        /* 0x405bf2 */
{
    static const int points[9] = {0, 10, 6, 4, 3, 2, 1, 0, 0};
    int i, what = 0, level;
    *nfresh = 0;
    if (!g_arc.on || race < 0 || race >= g_arc.nplan || g_arc.plan[race].done)
        return 0;
    for (i = 0; i < 8; i++) {
        arcade_driver *d = &g_arc.driver[i];
        d->grid = place[i], d->points += points[place[i]];
        snprintf(d->name, sizeof d->name, "%s", i ? name[i] : g_arc.name);
    }
    g_arc.score += points[place[0]];
    rank();
    memcpy(g_table_after, g_arc.driver, sizeof g_table_after);
    g_arc.plan[race].done = 1;
    level = ++g_arc.next / g_arc.per;
    if (level > g_arc.level) {
        if (g_arc.driver[0].standing >= 4)
            what = ARCADE_OVER, g_arc.on = 0;
        else if (g_arc.next == g_arc.nplan)
            what = ARCADE_WON, g_arc.on = 0, hall_of_fame();
        else
            for (what = ARCADE_UP, g_arc.level = level, i = 0; i < 8; i++)
                g_arc.driver[i].points = 0, g_arc.driver[i].standing = 8;
    }
    if (g_arc.on && place[0] < 4)
        for (g_arc.tops++, i = 0; i < g_arc.ncars; i++)
            if (!g_arc.car[i].open && g_arc.car[i].need <= g_arc.tops)
                g_arc.car[i].open = 1, fresh[(*nfresh)++] = i;
    save();
    return what;
}
