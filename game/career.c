/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - the rules of the championship, see career.h and docs/career.md. */
#define _CRT_SECURE_NO_WARNINGS
#include <ctype.h>
#include <math.h>
#include <time.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "career.h"
#include "menu.h"
#include "films.h"
#include "tables.h"
#include "cheat.h"

#define T(en, de) (g_set.german ? (de) : (en))
enum { CLIPS = 8 };

career_game g_car_game;
int g_class, g_career_nnews, g_career_ended;
char g_career_news[6][96];
static char g_file[300], g_clip[CLIPS][64];
static int g_nclip, g_can;

static void news(const char *text)
{
    if (g_career_nnews < 6)
        snprintf(g_career_news[g_career_nnews++], sizeof *g_career_news, "%s", text);
}

static int in(int v, int lo, int hi) { return v >= lo && v <= hi; }

static void book(int kind, int amount, const char *what)  /* every change of the money, for the account */
{
    career_game *g = &g_car_game;
    career_booking *b;
    if (!amount)
        return;
    if (g->nbook == 64)
        memmove(g->book, g->book + 1, sizeof *g->book * 63), g->nbook--;
    b = &g->book[g->nbook++];
    b->kind = kind, b->cls = g_class, b->amount = amount;
    snprintf(b->what, sizeof b->what, "%s", what ? what : "");
    for (char *p = b->what; *p; p++)
        *p = *p == ';' ? ',' : *p;
}

static const char *car_title(const char *dir)
{
    int i;
    for (i = 0; i < g_ncars; i++)
        if (!_stricmp(g_cars[i].dir, dir))
            return g_cars[i].title;
    return dir;
}

const char *career_track_title(const char *dir, const char *level)
{
    int i;
    for (i = 0; i < g_nlevels; i++)
        if (!_stricmp(g_levels[i].dir, dir) && !_stricmp(g_levels[i].level, level))
            return g_levels[i].title;
    return level;
}

static void tally(int place, int won, int out)            /* a race of any kind is over */
{
    int *t = g_car_game.tally;
    t[TALLY_RACES]++, t[TALLY_WINS] += place == 1 && !out, t[TALLY_PODIUM] += place <= 3 && !out, t[TALLY_PRIZE] += won, t[TALLY_OUT] += out != 0;
}
int career_possible(void) { return g_can; }

/* ---- the player's nice_2.dat ---- */
static double constant(const char *name)                 /* of the table SV */
{
    char s[30];
    int r = table_find("SV", "VarName", name);
    table_text("SV", r, "StringWert", s, sizeof s);
    return table_number("SV", r, s[0] ? "StringWert" : "StandardWert");
}

int career_fact(const char *car, const char *column) { return (int)table_number("AutoDB", table_find("AutoDB", "InternerAutoname", car), column); }
int career_price(const char *car) { return career_fact(car, "Preis"); }

void career_show(const char *path)
{
    if (g_nclip < CLIPS)
        snprintf(g_clip[g_nclip++], sizeof *g_clip, "%s", path);
}

void career_clip(const char *group)
{
    char s[64], file[64] = "";
    int i, n = table_rows("EddiDB"), found = 0;
    if (!g_set.eddi)
        return;
    if (strchr(group, '.'))
        snprintf(file, sizeof file, "%s", group);
    for (i = 0; i < n && !strchr(group, '.'); i++) {     /* one of them by lot */
        table_text("EddiDB", i, "AVIGruppe", s, sizeof s);
        if (!strcmp(s, group) && rand() % ++found == 0)
            table_text("EddiDB", i, "AVIDateiname", file, sizeof file);
    }
    if (found && g_set.eddi > 1 && !strcmp(group, "MSchaftPlatz456") && rand() % 5 == 0)
        strcpy(file, "EddiAVIs\\m456_1.avi");           /* on the disc, but not in the table */
    if (found && g_set.eddi > 1 && !strcmp(group, "Wrecked") && rand() % 6 == 0)
        strcpy(file, "EddiAVIs\\spiler03.avi");
    if (file[0] && g_nclip < CLIPS)
        snprintf(g_clip[g_nclip++], sizeof *g_clip, "%s", file);
}

int career_next_clip(char *path, int size)
{
    if (!g_nclip)
        return 0;
    snprintf(path, (size_t)size, "%s", g_clip[0]);
    memmove(g_clip[0], g_clip[1], sizeof g_clip - sizeof *g_clip), g_nclip--;
    return 1;
}

void career_remarks(void)
{
    const career_class *c = &g_car_game.c[g_class];
    if (g_car_game.use[g_class] < 0)
        eddi_once(8 + g_class, "fehler01");              /* no car */
    else if (c->season < 2 && !c->next && !g_car_game.c[0].next && !g_car_game.c[1].next && !g_car_game.c[2].next)
        ;                                                /* he has just welcomed the player */
    else {
        eddi_once(2, "anfang05");
        if (c->next == career_races(c) - 1)
            eddi_once(3, "spiler04");
        if (g_nclip < 2 && c->next < career_races(c))
            eddi_track(c->plan[c->next].level);
    }
}

void career_shop_remarks(void)
{
    const career_car *m = career_mine();
    if (m && career_repair_cost(m) > 0)
        eddi_once(4, "allgem07");
}

void career_answer(const char *name)
{
    char s[64];
    table_text("Requester", table_find("Requester", "Name", name), "EddiAVIs", s, sizeof s);
    if (s[0])
        career_clip(s);
}

char *career_money(char *s, int n)
{
    char a[16];
    int i, k = 0, len = snprintf(a, sizeof a, "%d", n);
    for (i = 0; i < len; i++) {
        if (i && (len - i) % 3 == 0 && a[i - 1] != '-')
            s[k++] = g_set.german ? '.' : ',';
        s[k++] = a[i];
    }
    s[k] = 0;
    return s;
}

static int career_races2(const career_class *c, int races) { return c->ko & 1 ? 7 : races; }
int career_races(const career_class *c) { return career_races2(c, g_car_game.races); }

int career_left(const career_class *c)
{
    int k, n = 0;
    for (k = 0; k < 8; k++)
        n += !c->out[k];
    return n;
}

/* ---- file ---- */
void career_save(void)
{
    const career_game *g = &g_car_game;
    char part[310];
    FILE *f;
    int i, k;
    if (!g_file[0] || !g->on)
        return;
    snprintf(part, sizeof part, "%s.new", g_file);
    if ((f = fopen(part, "w")) == NULL)
        return;
    fprintf(f, "G;3;%d;%d;%d;%d;%d;%d;%d;%d;%d;%d;%d;%d;%d\n", g->races, g->money, g->str[0], g->str[1], g->str[2], g->str[3], g->sponsor, g->keys, g->use[0], g->use[1], g->use[2], g->use[3], g->at);
    for (i = 0; i < 3; i++) {
        const career_class *c = &g->c[i];
        fprintf(f, "C;%d;%d;%d;%d;%d\n", c->league, c->next, c->season, c->placed, c->paid);
        for (k = 0; k < 8; k++)
            fprintf(f, "D;%d;%d;%s;%s\n", c->points[k], c->grid[k], c->rival[k][0] ? c->rival[k] : "-", c->name[k][0] ? c->name[k] : "-");
        fprintf(f, "K;%d", c->ko);
        for (k = 0; k < 8; k++)
            fprintf(f, ";%d", c->out[k]);
        fputc('\n', f);
        if (c->series)
            fputs("N;1\n", f);
        fprintf(f, "Q;%d;%d\n", c->best, c->best_league);
        for (k = 0; k < c->nbefore + c->nnow; k++) {
            const career_race_done *r = k < c->nbefore ? &c->before[k] : &c->now[k - c->nbefore];
            fprintf(f, "H;%d;%d;%d;%d;%d;%s\n", k >= c->nbefore, r->place, r->points, r->standing, r->prize, r->track);
        }
        for (k = 0; k < career_races(c); k++)
            fprintf(f, "R;%s;%s;%d\n", c->plan[k].dir, c->plan[k].level, c->plan[k].weather);
    }
    for (i = 0; i < g->ncar; i++) {
        const career_car *c = &g->car[i];
        fprintf(f, "A;%s;%d;%d;%d;%d;%d;%d;%d;%d", c->car, c->paint, c->part[0], c->part[1], c->part[2], c->part[3], c->part[4], c->nitro, c->km);
        for (k = 0; k < 12; k++)
            fprintf(f, ";%d", c->wear[k]);
        fprintf(f, ";%d\n", c->hired);
    }
    fprintf(f, "P;%d\n", g->driver);
    for (i = 0; i < 22; i++)
        if (g->item[i])
            fprintf(f, "W;%d;%d\n", i, g->item[i]);
    fprintf(f, "X;%d", g->active);
    for (i = 0; i < 24; i++)
        fprintf(f, ";%d", g->set[i / 8][i % 8]);
    fprintf(f, "\n");
    if (g->special)
        fprintf(f, "S;%d;%s;%s;%d\n", g->special, g->where.dir, g->where.level, g->where.weather);
    fputs("T", f);
    for (i = 0; i < TALLIES; i++)
        fprintf(f, ";%d", g->tally[i]);
    fputc('\n', f);
    for (i = 0; i < g->nbook; i++)
        fprintf(f, "B;%d;%d;%d;%s\n", g->book[i].kind, g->book[i].cls, g->book[i].amount, g->book[i].what);
    if (g->market)
        fprintf(f, "U;%u\n", g->seed);
    for (i = 0; i < g->nused; i++) {
        const career_car *c = &g->used[i];
        fprintf(f, "O;%d;%s;%d;%d;%d;%d;%d;%d;%d;%d", g->used_age[i], c->car, c->paint, c->part[0], c->part[1], c->part[2], c->part[3], c->part[4], c->nitro, c->km);
        for (k = 0; k < 12; k++)
            fprintf(f, ";%d", c->wear[k]);
        fputc('\n', f);
    }
    fputs("E\n", f);
    i = ferror(f);
    if (fclose(f) || i)
        return;
    remove(g_file);
    rename(part, g_file);
}

int career_load(const char *file, const char *dir)
{
    career_game g = {0};
    char line[300];
    char first[20];
    int cls = -1, d = 0, r = 0, end = 0, good = 1, sets = 0, i, k;
    FILE *f;
    memset(&g_car_game, 0, sizeof g_car_game);
    g_car_game.races = 8, g.driver = -1, g.use[3] = -1;
    snprintf(g_file, sizeof g_file, "%s", file);
    g_can = tables_load(dir) && table_rows("SV") && table_rows("AutoDB") && table_rows("EddiDB") && table_rows("Sponsoren") && table_rows("FahrerDB");
    if (!g_can || !file[0] || (f = fopen(file, "r")) == NULL)
        return g_can;
    while (good && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (*line == 'G')
        {
            static const int bad[4] = {80, 85, 75, 90};  /* 0x47e0b0: a strength out of 40 .. 120 (the last 60 .. 120) becomes this */
            good = !strncmp(line, "G;3;", 4) && sscanf(line, "G;%d;%d;%d;%d;%d;%d;%d;%d;%d;%d;%d;%d;%d;%d", &g.on, &g.races, &g.money, &g.str[0], &g.str[1], &g.str[2], &g.str[3],
                                                        &g.sponsor, &g.keys, &g.use[0], &g.use[1], &g.use[2], &g.use[3], &g.at) >= 12 && (g.on = 1) != 0
                   && in(g.races, 4, 16) && in(g.sponsor, -1, table_rows("Sponsoren") - 1);
            g.at = good && in(g.at, 0, table_rows("StreckenDB") - 1) ? g.at : 0;
            for (k = 0; good && k < 4; k++)
                g.str[k] = in(g.str[k], k < 3 ? 40 : 60, 120) ? g.str[k] : bad[k];
        }
        else if (*line == 'C' && ++cls < 3) {
            career_class *c = &g.c[cls];
            good = sscanf(line, "C;%d;%d;%d;%d;%d", &c->league, &c->next, &c->season, &c->placed, &c->paid) >= 4 && in(c->league, 0, 3) && in(c->next, 0, 15);
            d = r = 0;
        } else if (*line == 'K' && in(cls, 0, 2)) {
            career_class *c = &g.c[cls];
            int *o = c->out;
            good = sscanf(line, "K;%d;%d;%d;%d;%d;%d;%d;%d;%d", &c->ko, o, o + 1, o + 2, o + 3, o + 4, o + 5, o + 6, o + 7) == 9 && !o[0];
        } else if (*line == 'N' && in(cls, 0, 2))
            g.c[cls].series = 1;
        else if (*line == 'D' && in(cls, 0, 2) && d < 8) {
            career_class *c = &g.c[cls];
            good = sscanf(line, "D;%d;%d;%31[^;];%19[^;]", &c->points[d], &c->grid[d], c->rival[d], c->name[d]) == 4 && in(c->grid[d], 1, 8);
            d++;
        } else if (*line == 'R' && in(cls, 0, 2) && r < 16) {
            career_race *p = &g.c[cls].plan[r++];
            good = sscanf(line, "R;%23[^;];%23[^;];%d", p->dir, p->level, &p->weather) == 3 && in(p->weather, 0, 7);
        } else if (*line == 'A' && g.ncar < 16) {
            career_car *c = &g.car[g.ncar++];
            int *w = c->wear;
            good = sscanf(line, "A;%31[^;];%d;%d;%d;%d;%d;%d;%d;%d;%d;%d;%d;%d;%d;%d;%d;%d;%d;%d;%d;%d;%d", c->car, &c->paint, &c->part[0], &c->part[1], &c->part[2], &c->part[3],
                          &c->part[4], &c->nitro, &c->km, w, w + 1, w + 2, w + 3, w + 4, w + 5, w + 6, w + 7, w + 8, w + 9, w + 10, w + 11, &c->hired) == 22;
            for (k = 0; k < PARTS; k++)
                good = good && in(c->part[k], 0, 5);
            for (k = 0; k < 12; k++)
                good = good && in(w[k], 0, 100);
        } else if (*line == 'P')
            good = sscanf(line, "P;%d", &g.driver) == 1 && in(g.driver, 0, table_rows("FahrerDB") - 1);
        else if (*line == 'W')
            good = sscanf(line, "W;%d;%d", &i, &k) == 2 && in(i, 0, 21) && in(k, 1, 999) && (g.item[i] = k) != 0;
        else if (*line == 'X') {
            const char *p = line + 1;
            good = sscanf(line, "X;%d", &g.active) == 1 && in(g.active, 0, 2), sets = 1;
            for (i = 0; good && i < 24; i++)
                good = (p = strchr(p + 1, ';')) != NULL && in(g.set[i / 8][i % 8] = atoi(p + 1), 0, 22);
        } else if (*line == 'S')
            good = sscanf(line, "S;%d;%23[^;];%23[^;];%d", &g.special, g.where.dir, g.where.level, &g.where.weather) == 4 && in(g.special, 1, table_rows("SpecialTrophys") + 3) && in(g.where.weather, 0, 7);
        else if (*line == 'Q' && in(cls, 0, 2))
            good = sscanf(line, "Q;%d;%d", &g.c[cls].best, &g.c[cls].best_league) == 2 && in(g.c[cls].best, 0, 8) && in(g.c[cls].best_league, 0, 3);
        else if (*line == 'H' && in(cls, 0, 2)) {
            career_class *c = &g.c[cls];
            career_race_done x = {0};
            int now;
            good = sscanf(line, "H;%d;%d;%d;%d;%d;%39[^\n]", &now, &x.place, &x.points, &x.standing, &x.prize, x.track) >= 5 && in(x.place, -8, 8) && in(x.standing, 1, 8);
            if (good && now && c->nnow < 16)
                c->now[c->nnow++] = x;
            else if (good && !now && c->nbefore < 16)
                c->before[c->nbefore++] = x;
        } else if (*line == 'T') {
            int *t = g.tally;
            good = sscanf(line, "T;%d;%d;%d;%d;%d;%d;%d", t, t + 1, t + 2, t + 3, t + 4, t + 5, t + 6) == TALLIES;
        } else if (*line == 'B' && g.nbook < 64) {
            career_booking *b = &g.book[g.nbook];
            good = sscanf(line, "B;%d;%d;%d;%39[^\n]", &b->kind, &b->cls, &b->amount, b->what) >= 3 && in(b->kind, 0, BOOKS - 1) && in(b->cls, 0, 2);
            g.nbook += good;
        } else if (*line == 'U')
            good = sscanf(line, "U;%u", &g.seed) == 1 && (g.market = 1) != 0;
        else if (*line == 'O' && g.nused < 80) {
            career_car *c = &g.used[g.nused];
            int *w = c->wear;
            memset(c, 0, sizeof *c);
            good = sscanf(line, "O;%d;%31[^;];%d;%d;%d;%d;%d;%d;%d;%d;%d;%d;%d;%d;%d;%d;%d;%d;%d;%d;%d;%d", &g.used_age[g.nused], c->car, &c->paint, &c->part[0], &c->part[1], &c->part[2],
                          &c->part[3], &c->part[4], &c->nitro, &c->km, w, w + 1, w + 2, w + 3, w + 4, w + 5, w + 6, w + 7, w + 8, w + 9, w + 10, w + 11) == 22 && in(g.used_age[g.nused], 0, 8);
            for (k = 0; k < 12; k++)
                good = good && in(w[k], 0, 100);
            g.nused += good;
        } else if (*line == 'E')
            end = d == 8 && cls == 2;
        else
            good = 0;
    }
    fclose(f);
    for (i = 0, k = 0; good && !sets && i < 22; i++)      /* a file from before the sets: what was bought makes the first */
        if (g.item[i] && k < 8)
            g.set[0][k++] = i + 1;
    for (i = 0; good && i < 24; i++)
        if (g.set[i / 8][i % 8] && !g.item[g.set[i / 8][i % 8] - 1])
            g.set[i / 8][i % 8] = 0;
    good = good && in(g.use[3], -1, g.ncar - 1);
    for (i = 0; i < 3; i++)
        good = good && in(g.use[i], -1, g.ncar - 1) && g.c[i].next < career_races2(&g.c[i], g.races) && g.c[i].plan[career_races2(&g.c[i], g.races) - 1].dir[0];
    while (good && g.driver < 0) {                       /* a file from before the figures: one that no rival has */
        g.driver = rand() % table_rows("FahrerDB"), table_text("FahrerDB", g.driver, "Vorname", first, sizeof first);
        for (i = 0; i < 24; i++)
            if (!strcmp(g.c[i / 8].name[i % 8], first))
                g.driver = -1;
    }
    for (i = 0; good && i < 24; i++)                     /* such files have drivers without a name, too */
        while (i % 8 && !strcmp(g.c[i / 8].name[i % 8], "-")) {
            int who = rand() % table_rows("FahrerDB");
            table_text("FahrerDB", who, "Vorname", first, sizeof first);
            for (k = 1; k < 8 && strcmp(g.c[i / 8].name[k], first); k++)
                ;
            if (k == 8 && who != g.driver)
                snprintf(g.c[i / 8].name[i % 8], sizeof first, "%s", first);
        }
    if (good && end && g.on)
        g_car_game = g;
    for (i = 2; i >= 0; i--)                             /* look at a class that can be driven */
        g_class = g_car_game.on && g_car_game.use[i] >= 0 ? i : g_class;
    return 1;
}

/* ---- a season ---- */
static int class_of(const char *car)                     /* 0 .. 2 as here, 3 the weapon cars of class 9, -1 not for sale */
{
    int k = career_fact(car, "Klassenzugehoerigkeit");
    return k >= 1 && k <= 3 ? k - 1 : k == 9 ? 3 : -1;
}

int career_drivers(void) { return table_rows("FahrerDB"); }
void career_about(int d, const char *column, char *out, int size) { table_text("FahrerDB", d, column, out, size); }
int career_who(int k) { return k ? table_find("FahrerDB", "Vorname", g_car_game.c[g_class].name[k]) : g_car_game.driver; }

void career_driver(int d)
{
    char now[20], old[20];
    int i, k;
    table_text("FahrerDB", d, "Vorname", now, sizeof now), table_text("FahrerDB", g_car_game.driver, "Vorname", old, sizeof old);
    for (i = 0; i < 3; i++)
        for (k = 1; k < 8; k++)
            if (!strcmp(g_car_game.c[i].name[k], now))
                snprintf(g_car_game.c[i].name[k], sizeof now, "%s", old);
    g_car_game.driver = d;
    career_save();
}

static void basic_pay(int cls);
static void season(int cls)
{
    career_class *c = &g_car_game.c[cls];
    int i, k, n = 0, list[64], used[64] = {0}, tracks = g_nlevels - g_nhidden, nlev = tracks < 64 ? tracks : 64;
    c->next = c->placed = c->paid = c->series = 0, c->season++;
    memcpy(c->before, c->now, sizeof c->now), c->nbefore = c->nnow, c->nnow = 0;
    memset(c->out, 0, sizeof c->out), memset(c->plan, 0, sizeof c->plan);
    basic_pay(cls);
    for (i = 0; i < career_races(c) && nlev; i++) {     /* every track once before one comes again */
        do
            k = rand() % nlev;
        while (used[k] > i / nlev);
        used[k]++;
        snprintf(c->plan[i].dir, sizeof c->plan[i].dir, "%s", g_levels[k].dir), snprintf(c->plan[i].level, sizeof c->plan[i].level, "%s", g_levels[k].level);
        c->plan[i].weather = rand() % 3 ? 0 : rand() % 8;
    }
    for (n = i = 0; i < career_drivers() && i < 64; i++)
        if (i != g_car_game.driver)
            list[n++] = i;
    for (k = 1; k < 8 && n >= k; k++) {                  /* seven others by lot */
        int t = list[k - 1];
        i = k - 1 + rand() % (n - k + 1), list[k - 1] = list[i], list[i] = t;
        table_text("FahrerDB", list[k - 1], "Vorname", c->name[k], sizeof c->name[k]);
    }
    for (n = i = 0; i < g_ncars && n < 64; i++)
        if (g_cars[i].klass == cls + 1 && !g_cars[i].demo && !cheat_is_car(g_cars[i].dir))
            list[n++] = i;
    for (i = n - 1; i > 0; i--) {
        int t = list[i];
        k = rand() % (i + 1), list[i] = list[k], list[k] = t;
    }
    for (k = 0; k < 8; k++) {
        c->points[k] = 0, c->grid[k] = k ? k : 8;
        if (n)
            snprintf(c->rival[k], sizeof c->rival[k], "%s", g_cars[list[k % n]].dir);
    }
}

void career_mode(int ko)
{
    career_class *c = &g_car_game.c[g_class];
    if (c->next || c->ko == ko)
        return;
    c->ko = ko, c->season--;
    season(g_class);                                     /* other races, so a new plan */
    career_save();
}

void career_new(int races, int driver, int ko, int league)
{
    career_game *g = &g_car_game;
    int i;
    memset(g, 0, sizeof *g);
    g->on = 1, g->races = races, g->money = (int)constant("STARTKAPITAL"), g->sponsor = -1, g->driver = driver;
    g->str[0] = 66, g->str[1] = 64, g->str[2] = 62, g->str[3] = 66;     /* the defaults of n2game.opt (0x47df40) */
    for (i = 0; i < 3; i++)
        g->use[i] = -1, g->c[i].ko = ko, g->c[i].league = league, season(i);
    g->use[3] = -1;
    g_class = 0, g_career_nnews = 0;
    career_clip("SpStartMSchaft");
    career_save();
}

void career_cheat(int word)                               /* the career's cheat words (docs/features.md) */
{
    career_game *g = &g_car_game;
    career_car *m = career_mine();
    int i;
    if (!g->on)
        return;
    if (word == CAREER_HILDEGARD)                         /* 0x4beb72: the player's money + 250 000 */
        g->money += 250000, book(BOOK_PRIZE, 250000, "HILDEGARD");
    else if ((word == CAREER_LISELOTTE || word == CAREER_LIKEPAMELA) && m && !m->hired) {      /* 0x5320e0: all parts level 5 and nitro, free */
        for (i = 0; i < PARTS; i++)
            m->part[i] = 5;
        m->nitro = 1;
    } else if (word == CAREER_LISELOTTE + 100) {          /* 0x4f32f3, the weapons' set-up: every load 99 */
        for (i = 0; i < 22; i++)
            if (g->item[i])
                g->item[i] = 100;
    } else if (word == CAREER_ARMANDA)                   /* 0x499da0: each class one league up, at most the last */
        for (i = 0; i < 3; i++)
            g->c[i].league += g->c[i].league < 3;
    else
        return;
    career_save();
}

career_car *career_weapon_car(void)
{
    int u = g_car_game.use[3];
    return g_car_game.on && u >= 0 && u < g_car_game.ncar ? &g_car_game.car[u] : NULL;
}

career_car *career_mine(void)
{
    int u = g_car_game.use[g_class];
    return g_car_game.on && u >= 0 && u < g_car_game.ncar ? &g_car_game.car[u] : NULL;
}

int career_strength(int index)                             /* 0x47e080, dynamic difficulty (the default of n2game.opt); index: class 1 .. 3 = 0 .. 2, other cars 3 */
{
    career_game *g = &g_car_game;
    char a[8], b[8], letter = "RAPM"[g->c[g_class].league];
    int lo, hi;
    if (index == 3) {                                    /* the mean of the three, at least 66 (0x47e86c) */
        g->str[3] = (g->str[0] + g->str[1] + g->str[2] + 3) / 3;
        return g->str[3] = g->str[3] < 66 ? 66 : g->str[3];
    }
    snprintf(a, sizeof a, "GSMIN%c", letter), snprintf(b, sizeof b, "GSMAX%c", letter);
    lo = (int)constant(a), hi = (int)constant(b);
    /* the class's value clamped to the league's limits; the race gives it back unchanged and 0x47e020 keeps it (0x45e3ba) */
    return g->str[index] = g->str[index] < lo ? lo : g->str[index] > hi ? hi : g->str[index];
}

int career_standing(int d)
{
    const career_class *c = &g_car_game.c[g_class];
    int k, s = 1;
    if (c->out[d])
        return c->out[d];
    for (k = 0; k < 8; k++)
        s += k != d && !c->out[k] && (c->points[k] > c->points[d] || (c->points[k] == c->points[d] && c->grid[k] < c->grid[d]));
    return s;
}

/* ---- money ---- */
static int part_worth(const career_car *c, int part, int level)       /* 0x48ebe0: (1 + r / 1000) multiplied level times, - 1, x price, cut to whole $ */
{
    static const int rise[PARTS + 2] = {100, 5, 10, 20, 10, -1, 10};      /* 0x5848a8 by the part's number; 6 = nitro */
    double f = 1, step = 1.0 - rise[part] * -0.001;
    int k;
    for (k = 0; k < level; k++)
        f *= step;
    return (int)((f - 1) * career_price(c->car));
}

int career_part_cost(const career_car *c, int part)
{
    return c->part[part] < 5 ? part_worth(c, part, c->part[part] + 1) : 0;    /* PreisNeu<part> of the save (0x4a2e1d): the whole worth of the next level, paid at 0x531db3 */
}

int career_nitro_cost(const career_car *c) { return c->nitro ? 0 : part_worth(c, 6, 1); }     /* 0x48ebe0 with part 6, level 1 */

int career_repair_cost(const career_car *c)              /* 0x48ecf0 */
{
    static const int rate[12] = {35, 5, 12, 7, 25, 0, 12, 7, 16, 0, 0, 0},       /* 0x5848c0 and the jump table 0x48ee8c, by damage */
                     part[12] = {PART_ENGINE, PART_TYRES, PART_BRAKES, PART_SUSPENSION, PART_BODY, -1, -1, PART_SUSPENSION, -1, -1, -1, -1};
    static const int item[7] = {0, 1, 2, 4, 3, 8, 6};    /* the total 0x48e0cf: these items, each cut to whole $; 7 is not in it */
    int k, sum = 0, price = career_price(c->car);
    for (k = 0; k < 7; k++) {
        int i = item[k];
        double q = (double)20 * rate[i] * c->wear[i] * 1e-6;    /* RepSatz% (20 unless set) x rate x damage x 1e-6 */
        sum += (int)((price + (part[i] >= 0 ? part_worth(c, part[i], c->part[part[i]]) : 0)) * q);
    }
    return sum;
}

static int value(const career_car *c, int share)          /* 0x48f040 (Verk% 60) and 0x48eed0 (Kauf% 90): whole $ all the way */
{
    int v = career_price(c->car), k, r;
    for (k = 0; k < PARTS; k++)
        v += part_worth(c, k, c->part[k]);
    v += part_worth(c, 6, c->nitro != 0);
    r = share * v / 100 - (c->km >> 1) - career_repair_cost(c);
    return r > 0 && !c->hired ? r : 0;
}

int career_worth(const career_car *c) { return value(c, 60); }
int career_used_price(const career_car *c) { int r = value(c, 90); return r > 1000 ? r : 1000; }

static int pay(int sum, int kind, const char *what)
{
    if (sum > g_car_game.money) {
        g_set.eddi > 1 ? eddi_say("geld01|geld02|geld03|geld05|geld06") : career_answer("keinMoos");
        return 0;
    }
    g_car_game.money -= sum, book(kind, -sum, what);
    return 1;
}

int career_buy(const char *car, int paint)
{
    career_game *g = &g_car_game;
    int cls = class_of(car), price = career_price(car);
    if (price <= 0 || !in(cls, 0, 2) || g->ncar == 16 || !pay(price, BOOK_BUY, car_title(car)))      /* class 9 is only hired (0x52d559) */
        return 0;
    memset(&g->car[g->ncar], 0, sizeof *g->car);
    snprintf(g->car[g->ncar].car, sizeof g->car[0].car, "%s", car), g->car[g->ncar].paint = paint;
    g->use[cls] = g->ncar++, g_class = cls < 3 ? cls : g_class;
    if (g->money < price / 20)
        eddi_say("geld04");                              /* "a real finance manager" */
    career_save();
    return 1;
}

/* ---- the used cars (N2_FAHRZEUGMARKT1, 0x48c390 and 0x48f830) ---- */
static int lot(int n)
{
    g_car_game.seed = g_car_game.seed * 1664525u + 1013904223u;
    return (int)((g_car_game.seed >> 8) % (unsigned)n);
}

static void used_make(const char *car)                   /* 0x48f830 with "used" */
{
    static const int lo[6] = {0, 0, 20, 30, 40, 50}, span[6] = {20, 20, 10, 10, 10, 49}, slot[6] = {0, 1, 2, 3, 4, 8};     /* 0x48fa60..0x48fd8c */
    career_game *g = &g_car_game;
    career_car *c = &g->used[g->nused];
    int band[6] = {0, 1, 2, 3, 4, 5}, k;
    memset(c, 0, sizeof *c);
    snprintf(c->car, sizeof c->car, "%s", car), c->paint = lot(8);
    for (k = 5; k > 0; k--) {                            /* each part its own band of damage */
        int j = lot(k + 1), t = band[k];
        band[k] = band[j], band[j] = t;
    }
    for (k = 0; k < 6; k++)
        c->wear[slot[k]] = lo[band[k]] + span[band[k]] * lot(101) / 100;
    c->wear[7] = c->wear[3];                             /* both damages of the suspension */
    for (k = 0; k < PARTS; k++)                          /* the parts a level of 0 .. 5 each */
        c->part[k] = lot(6);
    c->nitro = lot(2);
    c->km = value(c, 90) * (lot(10) + 1) / 50;          /* 0x48fdb4 */
    g->used_age[g->nused++] = 0;
}

static int sv(const char *name, int fallback)            /* a value of SV with the program's default when the row is missing (0x4846e0) */
{
    return table_find("SV", "VarName", name) >= 0 ? (int)constant(name) : fallback;
}

static void market_step(void)                            /* 0x48c390, after a race */
{
    career_game *g = &g_car_game;
    int i, k, cls, n = table_rows("AutoDB"), last = sv("Angebotsdauer", 8);
    for (i = k = 0; i < g->nused; i++)                   /* an offer grows older and goes after Angebotsdauer races */
        if (++g->used_age[i] <= last)
            g->used[k] = g->used[i], g->used_age[k++] = g->used_age[i];
    g->nused = k;
    for (cls = 0; cls < 3; cls++) {                      /* each class keeps models / Geb/Neu used offers; the hired class 9 none (0x490520) */
        static int model[256], key[256], have[256];
        int m = 0, used = 0, want;
        for (i = 0; i < n && m < 256; i++) {
            char car[32];
            table_text("AutoDB", i, "InternerAutoname", car, sizeof car);
            if (class_of(car) == cls && career_price(car) > 0)
                model[m] = i, have[m] = career_used_count(car), used += have[m], m++;
        }
        want = m / sv("Geb/Neu", 3);
        if (used < want) {                               /* 0x490360: the models in a random order, those with more used offers first; one used offer each */
            for (i = 0; i < m; i++)
                key[i] = i;
            for (i = m - 1; i > 0; i--) {
                int j = lot(i + 1), t = key[i];
                key[i] = key[j], key[j] = t;
            }
            for (i = 1; i < m; i++)                      /* insertion sort as the comparator 0x490210 */
                for (k = i; k > 0 && (have[k] > have[k - 1] || (have[k] == have[k - 1] && key[k] > key[k - 1])); k--) {
                    int t = model[k]; model[k] = model[k - 1], model[k - 1] = t;
                    t = have[k], have[k] = have[k - 1], have[k - 1] = t;
                    t = key[k], key[k] = key[k - 1], key[k - 1] = t;
                }
            for (i = 0; i < want - used && g->nused < 80; i++) {
                char car[32];
                table_text("AutoDB", model[i], "InternerAutoname", car, sizeof car);
                used_make(car);
            }
        }
        while (used > want) {                            /* too many: random used offers of the class go */
            int at[80], na = 0;
            for (i = 0; i < g->nused; i++)
                if (class_of(g->used[i].car) == cls)
                    at[na++] = i;
            if (!na)
                break;
            i = at[lot(na)];
            memmove(&g->used[i], &g->used[i + 1], sizeof *g->used * (size_t)(g->nused - i - 1));
            memmove(&g->used_age[i], &g->used_age[i + 1], sizeof *g->used_age * (size_t)(g->nused - i - 1));
            g->nused--, used--;
        }
    }
}

static void market_open(void)                            /* the first look: the market is set up and takes one step (0x48bf00 -> 0x48c390) */
{
    if (g_car_game.market)
        return;
    g_car_game.market = 1, g_car_game.seed = (unsigned)time(NULL);
    market_step();
    career_save();
}

int career_used_count(const char *car)
{
    int i, n = 0;
    market_open();
    for (i = 0; i < g_car_game.nused; i++)
        n += !_stricmp(g_car_game.used[i].car, car);
    return n;
}

static int used_at(const char *car, int n)
{
    int i;
    for (i = 0; i < g_car_game.nused; i++)
        if (!_stricmp(g_car_game.used[i].car, car) && n-- == 0)
            return i;
    return -1;
}

const career_car *career_used(const char *car, int n) { int i = used_at(car, n); return i >= 0 ? &g_car_game.used[i] : NULL; }

int career_buy_used(const char *car, int n)
{
    career_game *g = &g_car_game;
    int i = used_at(car, n), cls = class_of(car), price;
    if (i < 0 || !in(cls, 0, 3) || (cls == 3 && g->use[3] >= 0) || g->ncar == 16)
        return 0;
    price = career_used_price(&g->used[i]);
    if (!pay(price, BOOK_BUY, car_title(car)))
        return 0;
    g->car[g->ncar] = g->used[i];
    g->use[cls] = g->ncar++, g_class = cls < 3 ? cls : g_class;
    memmove(&g->used[i], &g->used[i + 1], sizeof *g->used * (size_t)(g->nused - i - 1));
    memmove(&g->used_age[i], &g->used_age[i + 1], sizeof *g->used_age * (size_t)(g->nused - i - 1));
    g->nused--;
    career_save();
    return 1;
}

int career_fee(const char *car) { return career_price(car) / 100; }      /* 0x48f2f0 (`Leihpreis` 10 of 1000), 0x52df4c */

int career_hire(const char *car, int paint)
{
    career_game *g = &g_car_game;
    int cls = class_of(car);
    if (career_price(car) <= 0 || cls != 3 || g->use[3] >= 0 || g->ncar == 16)       /* only class 9: column Mietwagen = 0x48f290 */
        return 0;
    if (career_fee(car) > g->money) {
        career_answer("keinMoos");
        return 0;
    }
    memset(&g->car[g->ncar], 0, sizeof *g->car);
    snprintf(g->car[g->ncar].car, sizeof g->car[0].car, "%s", car), g->car[g->ncar].paint = paint, g->car[g->ncar].hired = 1;
    g->use[cls] = g->ncar++, g_class = cls < 3 ? cls : g_class;
    eddi_say("willis04|willis03");
    career_save();
    return 1;
}

int career_test(const char *car)
{
    if (!pay(career_fee(car), BOOK_TEST, car_title(car)))
        return 0;
    career_answer("Probefahrt");
    career_save();
    return 1;
}

static int track_row(void);
static int condition(const career_car *c)                /* 0x48f1b0: 100 - the weighted damages (0x5848d8) / 100; a car never driven 100 */
{
    static const int weight[12] = {35, 7, 25, 16, 5, 0, 0, 0, 12, 0, 0, 0};
    int k, sum = 0;
    if (!c->km)
        return 100;
    for (k = 0; k < 12; k++)
        sum += weight[k] * c->wear[k];
    return sum > 10000 ? -1 : (10000 - sum) / 100;
}

static void after_race(career_car *m);
static void hire_due(void) { after_race(career_mine()); }
static void after_race(career_car *m)                    /* 0x487000 after every race: transport costs (0x488d90), then 0x49e6b0 pays them and repairs the car */
{
    career_game *g = &g_car_game;
    char s[96], a[24], col[16];
    int row = track_row(), scene, k, cost;
    if (row >= 0) {                                      /* 0x465d30, mode 1: from the place of the last race, TKOSTENPAUSCHALE x StreckenDB[that row]["Szenario" + scene] */
        scene = (int)table_number("StreckenDB", row, "Szenario");
        snprintf(col, sizeof col, "Szenario%d", scene);
        for (k = 1; scene == 8 && k <= 3; k++)            /* scene 8 has three columns 81 .. 83; the track's own is the one that is 0 in its row */
            if (snprintf(col, sizeof col, "Szenario8%d", k), !table_number("StreckenDB", row, col))
                break;
        cost = sv("TKOSTENPAUSCHALE", 20) * (int)table_number("StreckenDB", g->at, col);
        if (cost) {
            g->money -= cost, book(BOOK_TRAVEL, -cost, "");
            snprintf(s, sizeof s, T("Transport costs: %s $", "Transportkosten: %s $"), career_money(a, cost)), news(s);
        }
        g->at = row;                                     /* 0x4875af */
    }
    if (!m)
        return;
    if (m->hired) {                                      /* 0x49e77d: the firm repairs it, free; the original asks no fee (0x48f2f0 only fills the market's table) */
        memset(m->wear, 0, sizeof m->wear);
        return;
    }
    if (condition(m) >= 99)
        return;
    cost = career_repair_cost(m);                        /* 0x49e7a4 */
    if (g_set.paid_repair) {                             /* own, switchable: paid, only when the money is enough */
        if (cost >= g->money)
            return;
        g->money -= cost, book(BOOK_REPAIR, -cost, car_title(m->car));
    } else if (cost >= g->money)                         /* the original: the first repair (0x49e7b8) only when it can be paid, and then the second */
        g->money -= cost, book(BOOK_REPAIR, -cost, car_title(m->car));      /* (0x49e7c3) finds nothing left to charge: free; else it repairs and charges, into debt */
    memset(m->wear, 0, sizeof m->wear);
    snprintf(s, sizeof s, T("Your car is repaired", "Dein Auto ist repariert")), news(s);
}

int career_sell(int n)
{
    career_game *g = &g_car_game;
    int i, k, cls;
    if (!in(n, 0, g->ncar - 1))
        return 0;
    cls = class_of(g->car[n].car);
    g->money += career_worth(&g->car[n]), book(BOOK_SELL, career_worth(&g->car[n]), car_title(g->car[n].car));
    if (!g->car[n].hired)
        eddi_say(g->ncar > 1 ? "DivAVIs\\autoweg" : "spiler05");
    memmove(&g->car[n], &g->car[n + 1], sizeof *g->car * (size_t)(g->ncar - n - 1)), g->ncar--;
    for (i = 0; i < 4; i++)
        g->use[i] = g->use[i] == n ? -1 : g->use[i] - (g->use[i] > n);
    for (k = 0; k < g->ncar && in(cls, 0, 3) && g->use[cls] < 0; k++)
        if (class_of(g->car[k].car) == cls)
            g->use[cls] = k;
    career_save();
    return 1;
}

int career_repair(int n)
{
    if (!pay(career_repair_cost(&g_car_game.car[n]), BOOK_REPAIR, car_title(g_car_game.car[n].car)))
        return 0;
    memset(g_car_game.car[n].wear, 0, sizeof g_car_game.car[n].wear);
    if (rand() % 3 == 0)
        eddi_say("willis01|willis08|willis13");
    career_save();
    return 1;
}

int career_tune(int n, int part)
{
    static const char *const clip[PARTS] = {"v8", "reifen", "bremse", "fahrwerk", "armor"};
    career_car *c = &g_car_game.car[n];
    char s[64];
    if (c->hired || c->part[part] > 4 || !pay(career_part_cost(c, part), BOOK_TUNE, car_title(c->car)))
        return 0;
    c->part[part]++;
    snprintf(s, sizeof s, "Tune_upS\\TuneAVIs\\%s.avi", part == PART_ENGINE && c->part[part] > 2 ? "v12" : clip[part]);
    career_clip(s);
    career_save();
    return 1;
}

int career_set_cost(const career_car *c)                  /* PreisKompSet (0x4a2f44): the prices of the next levels together */
{
    int k, sum = 0;
    for (k = 0; k < PARTS; k++)
        sum += career_part_cost(c, k);
    return sum;
}

int career_set(int n)                                     /* 0x531f26: every part one level up, those at 5 stay (0x48eb00 refuses 6) */
{
    career_car *c = &g_car_game.car[n];
    int k;
    if (c->hired || !career_set_cost(c) || !pay(career_set_cost(c), BOOK_TUNE, car_title(c->car)))
        return 0;
    for (k = 0; k < PARTS; k++)
        c->part[k] += c->part[k] < 5;
    career_clip("Tune_upS\\TuneAVIs\\kommplt.avi");
    career_save();
    return 1;
}

int career_nitro(int n)
{
    career_car *c = &g_car_game.car[n];
    if (c->hired || c->nitro || !pay(career_nitro_cost(c), BOOK_NITRO, car_title(c->car)))
        return 0;
    c->nitro = 1;
    career_clip("Tune_upS\\TuneAVIs\\nitro.avi");
    career_save();
    return 1;
}

/* ---- weapons and accessories: they belong to the driver, not to a car ---- */
int career_goods(int n, career_item *t)
{
    char s[8];
    int r;
    memset(t, 0, sizeof *t);
    snprintf(s, sizeof s, "%d", n);
    if ((r = table_find("Tuningteile", "NummerdesTuningteils", s)) < 0)
        return 0;
    table_text("Tuningteile", r, "NamedesTuningteils", t->name, sizeof t->name);
    t->price = (int)table_number("Tuningteile", r, "Kaufpreis"), t->ammo = (int)table_number("Tuningteile", r, "Kostenmunition");
    t->full = (int)table_number("Tuningteile", r, "AnzahlderMunition"), t->rivals = (int)table_number("Tuningteile", r, "VerwendetvonGegner");
    return t->full > 0;
}

int career_armed(void)
{
    int i, n = 0;
    for (i = 0; i < 22; i++)
        n += g_car_game.item[i] > 0;
    return n;
}

int career_load_cost(int n)
{
    career_item t;
    return g_car_game.item[n] && career_goods(n, &t) && g_car_game.item[n] <= t.full ? (t.full + 1 - g_car_game.item[n]) * t.ammo : 0;
}

int career_arm(int n)
{
    career_item t;
    int *has = &g_car_game.item[n], k;
    if (!career_goods(n, &t) || *has > t.full || (!*has && !pay(t.price, BOOK_ARMS, t.name)))
        return 0;
    if (!*has) {
        char s[8], avi[16], path[40];
        int *slot = g_car_game.set[g_car_game.active];
        *has = t.full + 1;
        for (k = 0; k < 8 && slot[k]; k++)                /* own: into a free place of the set for the races, else it waits in the store */
            ;
        if (k < 8)
            slot[k] = n + 1;
        snprintf(s, sizeof s, "%d", n);
        table_text("Tuningteile", table_find("Tuningteile", "NummerdesTuningteils", s), "AVIIndex", avi, sizeof avi);
        snprintf(path, sizeof path, "Tune_upS\\TuneAVIs\\%s.avi", avi);
        if (avi[0])
            career_clip(path);
    } else {
        k = t.full + 1 - *has;
        if (t.ammo && k * t.ammo > g_car_game.money)
            k = g_car_game.money / t.ammo;
        if (!pay(k ? k * t.ammo : t.ammo, BOOK_ARMS, t.name))
            return 0;
        *has += k;
    }
    career_save();
    return 1;
}

int career_set_next(int s, int place)                    /* own form of the drag and drop of ZSAbstimmung (0x4f3470) */
{
    int *slot = g_car_game.set[s], i, k, now = slot[place];
    for (i = 1; i <= 23; i++) {
        int n = (now + i) % 23;                          /* 1 .. 22 items, 0 empty */
        if (n && !g_car_game.item[n - 1])
            continue;
        for (k = 0; k < 8 && (!n || k == place || slot[k] != n); k++)
            ;
        if (k == 8) {
            slot[place] = n;
            career_save();
            return n;
        }
    }
    return now;
}

void career_rival_arms(short load[22])                   /* 0x4a0a60: four for everybody, four by lot, all loaded */
{
    static const int fixed[4] = {9, 5, 6, 8};
    career_item t;
    int i, n, tries;
    for (i = 0; i < 22; i++)
        load[i] = -1;
    for (i = 0; i < 4; i++)
        if (career_goods(fixed[i], &t))
            load[fixed[i]] = (short)t.full;
    for (n = tries = 0; n < 4 && tries < 500; tries++)
        if (career_goods(i = rand() % 22, &t) && t.rivals && load[i] < 0)
            load[i] = (short)t.full, n++;
}

/* ---- sponsors ---- */
int career_sponsors(void) { return table_rows("Sponsoren"); }

static void offer_of(int n, int cls, career_sponsor *s);
void career_offer(int n, career_sponsor *s) { offer_of(n, g_class, s); }

static void basic_pay(int cls)                            /* 0x4959a0 from N2Saison (0x466932): the basic amount when a class's season begins with the contract */
{
    career_game *g = &g_car_game;
    career_sponsor o;
    char s[96], a[24];
    if (g->sponsor < 0 || g->use[cls] < 0)
        return;
    offer_of(g->sponsor, cls, &o);
    g->money += o.basic, book(BOOK_SPONSOR, o.basic, o.name);
    snprintf(s, sizeof s, T("%s pays %s $", "%s zahlt %s $"), o.name, career_money(a, o.basic)), news(s);
}

static void offer_of(int n, int cls, career_sponsor *s)
{
    /* the table holds the Bonsai amounts; Classic and Premium are them x SPONFAKTCLASSIC / SPONFAKTPREMIUM, whole numbers (0x4c1fd0 .. 0x4c300d) */
    int f = cls == 2 ? 1 : (int)constant(cls ? "SPONFAKTCLASSIC" : "SPONFAKTPREMIUM");
    memset(s, 0, sizeof *s);
    table_text("Sponsoren", n, "SponsorName", s->name, sizeof s->name);
    table_text("Sponsoren", n, "Slogan", s->slogan, sizeof s->slogan);
    s->basic = (int)(table_number("Sponsoren", n, "Grundpr\xe4mie") * f);
    s->win = (int)(table_number("Sponsoren", n, "MSPlatz1Pr\xe4mie") * f), s->second = (int)(table_number("Sponsoren", n, "MSPlatz2u3Pr\xe4mie") * f);
    s->fourth = (int)(table_number("Sponsoren", n, "MSPlatz4u5Pr\xe4mie") * f), s->bonus = (int)(table_number("Sponsoren", n, "Vertragspr\xe4mie") * f);
    s->place = (int)table_number("Sponsoren", n, "Rennplazierung"), s->share = (int)table_number("Sponsoren", n, "Plazierungsh\xe4ufigkeit");
    s->standing = (int)table_number("Sponsoren", n, "Meisterschaftsplazierung");
}

/* 0x4966c0 / 0x496770: the contract bonus, once a season, when the place in the standings and the share of good races are reached;
   checked after each race and at the end of the season */
static void contract_bonus(career_class *c, const career_sponsor *o, int standing)
{
    char s[96], a[24];
    if (c->paid || standing > o->standing || c->placed < (career_races(c) * o->share + 99) / 100)
        return;
    c->paid = 1, g_car_game.money += o->bonus, book(BOOK_BONUS, o->bonus, o->name);
    snprintf(s, sizeof s, T("%s pays the contract bonus: %s $", "%s zahlt die Vertragspr\xe4mie: %s $"), o->name, career_money(a, o->bonus));
    news(s);
}

int career_may_sign(void)
{
    const career_game *g = &g_car_game;
    return g->sponsor < 0 || (!g->c[0].next && !g->c[1].next && !g->c[2].next);
}

int career_sign(int n)
{
    char s[64], file[24];
    int k;
    if (!in(n, 0, career_sponsors() - 1) || !career_may_sign())
        return 0;
    g_car_game.sponsor = n;
    for (k = 0; k < 3; k++)
        basic_pay(k);
    table_text("Sponsoren", n, "SponsorAVI", file, sizeof file);
    snprintf(s, sizeof s, "Sponsor\\SponAVIs\\%s.avi", file);
    career_clip(s);
    career_save();
    return 1;
}

/* ---- special races: cars of other classes, lent for the race ---- */
static int extra(void) { return g_car_game.special - table_rows("SpecialTrophys"); }      /* 1 fox hunting, 2 the same with weapons, 3 death match */
int career_hunt(void) { return extra() == 1 || extra() == 2 ? extra() : 0; }
int career_death(void) { return extra() == 3; }

int career_special(char *name, int size, int *klass)
{
    int r = g_car_game.special - 1;
    if (r < 0)
        return 0;
    if (career_death()) {
        snprintf(name, (size_t)size, "DEATH MATCH"), *klass = 9;
        return (int)constant("DMRENNPRAEMIEFKZ9");       /* 0x488c99 */
    }
    if (career_hunt()) {                                 /* with the own car */
        char sv[24];
        *klass = g_class + 1;
        snprintf(sv, sizeof sv, "FHRENNPRAEMIEFKZ%d", career_hunt() > 1 ? 9 : g_class + 1);               /* 0x488c06 */
        snprintf(name, (size_t)size, "%s", career_hunt() > 1 ? "SHOOT OUT - FOX HUNTING" : "FOX HUNTING");
        return (int)constant(sv);
    }
    *klass = (int)table_number("SpecialTrophys", r, "Klassenzugeh\xf6rigkeit");
    table_text("SpecialTrophys", r, "Rennmodus", name, size);
    return (int)table_number("SpecialTrophys", r, "RennPraemien");
}

static void offer(void)                                  /* own rule: every second race a new one, in place of the original's calendar */
{
    career_game *g = &g_car_game;
    int r, i, n = table_rows("SpecialTrophys"), tries, klass, was = g->special;
    g->special = 0;
    for (tries = 0; tries < 50 && n && g_nlevels && !g->special; tries++) {
        if ((r = rand() % (n + 3)) >= n) {
            if (r + 1 != was)
                g->special = r + 1;
            continue;
        }
        klass = (int)table_number("SpecialTrophys", r, "Klassenzugeh\xf6rigkeit");
        for (i = 0; i < g_ncars; i++)
            if (g_cars[i].klass == klass && !cheat_is_car(g_cars[i].dir) && (r + 1 != was || n == 1))
                g->special = r + 1;
    }
    i = rand() % (g_nlevels ? g_nlevels - g_nhidden : 1);
    if (g->special)
        snprintf(g->where.dir, sizeof g->where.dir, "%s", g_levels[i].dir), snprintf(g->where.level, sizeof g->where.level, "%s", g_levels[i].level), g->where.weather = rand() % 3 ? 0 : rand() % 8;
}

static void place_clip(int p, int out) { career_place_clip(p, out); }
void career_place_clip(int p, int out)
{
    char clip[16];
    if (out)
        career_clip(out == 1 ? "Wrecked" : "RAbbruch");
    else {
        if (rand() & 1)
            snprintf(clip, sizeof clip, p < 4 ? "RPlatz%d" : p < 6 ? "RPlatz45" : p < 8 ? "RPlatz67" : "RPlatz8", p);
        else
            snprintf(clip, sizeof clip, p < 4 ? "Sieger%d" : "Looser", p);
        career_clip(clip);
    }
}

static char g_track_level[24];
static int g_track_way;

void career_track(const char *level, int way)
{
    snprintf(g_track_level, sizeof g_track_level, "%s", level ? level : ""), g_track_way = way & 3;
}

/* StreckenRang of the table Rekorde for the track, its way and the class of the cars (0x469600 fills the track objects +0x58 + 4 x class, read by 0x494d10) */
static int track_row(void)                                /* the row of StreckenDB of the race's track, a reversed twin as its track; -1 none */
{
    char name[24];
    int i, row;
    for (i = 0; g_track_level[i] && i < 23; i++)
        name[i] = (char)toupper((unsigned char)g_track_level[i]);
    name[i] = 0;
    if ((row = table_find("StreckenDB", "RealNameEngine", name)) < 0 && name[0] == 'R')
        row = table_find("StreckenDB", "RealNameEngine", name + 1);
    return row;
}

static int track_rank(int klass)
{
    char name[24];
    int i, row, way = g_track_way, scene, variant;
    for (i = 0; g_track_level[i] && i < 23; i++)
        name[i] = (char)toupper((unsigned char)g_track_level[i]);
    name[i] = 0;
    if ((row = table_find("StreckenDB", "RealNameEngine", name)) < 0 && name[0] == 'R')       /* a reversed twin */
        row = table_find("StreckenDB", "RealNameEngine", name + 1), way ^= 1;
    if (row < 0)
        return 0;
    scene = (int)table_number("StreckenDB", row, "Szenario"), variant = (int)table_number("StreckenDB", row, "VariantenNummer");
    for (i = 0; i < table_rows("Rekorde"); i++)
        if ((int)table_number("Rekorde", i, "Szenario") == scene && (int)table_number("Rekorde", i, "VariantenNummer") == variant
            && (int)table_number("Rekorde", i, "Uhrzeigersinn") == (way & 1) && (int)table_number("Rekorde", i, "Spiegelung") == (way >> 1)
            && (int)table_number("Rekorde", i, "Klassenzugehoerigkeit") == klass)
            return (int)table_number("Rekorde", i, "StreckenRang");
    return 0;
}

/* 0x489740: every pot x (1 + rank of the track x factor / 100), cut; the factor is the league's in a championship race and 1 in all others */
static int ranked(int pot, int klass, float factor) { return (int)(pot * (1.0 - track_rank(klass) * (double)factor * -0.01)); }

/* 0x488640: whole $ of the season's money a race, x laps / 3 */
static int per_laps(int money, int laps) { return (int)((double)laps * money * 0.3333333333333333); }

double career_pot(int laps, int series)                  /* kinds of race 0 (series) and 1 (championship) */
{
    static const char *const prize[3] = {"SAISONPRAEMIEFKZ1", "SAISONPRAEMIEFKZ2", "SAISONPRAEMIEFKZ3"};
    const career_class *c = &g_car_game.c[g_class];
    int plus = (int)constant("RENNENPLUS"), base = (int)(constant(prize[g_class]) / (double)(career_races(c) + (plus > 0 ? plus : 0)));
    return ranked(per_laps(base, laps), g_class + 1, series ? 1.0f : (float)career_prize(c->league));
}

/* 0x488faf: races of all kinds but the hunts and the death match pay by the place at the end of every lap: pot x points / all points, cut */
int career_share(int pot, int points, int laps, int n, int klass)
{
    int won = (int)((double)pot * points / (laps * n * (n + 1) / 2));
    /* 0x489075: in the Premium class x (1 - SHWert / 100); a car from AutoDB, which has no such column, gets -1 (0x48e986), so it is x 1.01 */
    return klass == 1 ? (int)(won * (1.0 - -1 * 0.01)) : won;
}


void career_series_done(int p, int points, int laps, int out, int km)
{
    char s[96], a[24];
    career_car *m = career_mine();
    int won;
    won = out == 2 ? 0 : career_share((int)career_pot(laps, 1), points, laps, 8, g_class + 1);
    g_car_game.money += won, g_car_game.c[g_class].series = 1, g_career_nnews = g_career_ended = 0;
    book(BOOK_SERIES, won, ""), tally(p, won, out);
    if (m)
        m->km += km;
    snprintf(s, sizeof s, T("Race series: place %d, prize money %s $", "Rennserie: Platz %d, Preisgeld %s $"), p, career_money(a, won));
    news(s);
    hire_due();
    place_clip(p, out);
    career_save();
}

void career_special_done(int p, int points, int laps, int out)
{
    static const int part[8] = {11, 7, 5, 4, 3, 2, 1, 1};                  /* 0x4892b4, of 34: the death match pays by place */
    char s[96], a[24], name[40];
    int klass, won = career_special(name, sizeof name, &klass);
    if (career_death())                                  /* kind 5: not by the laps; 0x4893f0: pot x (part / 34) */
        won = out == 2 ? 0 : (int)(ranked(won, 9, 1) * (part[p - 1] / 34.0));
    else                                                 /* kind 2 */
        won = out == 2 ? 0 : career_share(ranked(per_laps(won, laps), klass, 1), points, laps, 8, klass);
    book(BOOK_SPECIAL, won, name), tally(p, won, out);
    after_race(career_death() ? career_weapon_car() : career_mine());
    g_car_game.money += won, g_car_game.special = 0, g_career_nnews = g_career_ended = 0;
    snprintf(s, sizeof s, T("%s: place %d, prize money %s $", "%s: Platz %d, Preisgeld %s $"), name, p, career_money(a, won));
    news(s);
    place_clip(p, out);
    career_save();
}

void career_hunt_done(int fox, int won, int laps, int out, int km)     /* 0x488ec0: 90 % for the side that wins, 10 % for the other */
{
    char s[96], a[24], name[40];
    int klass, pot = career_special(name, sizeof name, &klass), sum;
    pot = ranked(per_laps(pot, laps), klass, 1);         /* kinds 3 and 4 */
    sum = out == 2 ? 0 : fox ? (int)(pot * (won ? 0.9 : 0.1)) : (int)(pot * (won ? 0.9 : 0.1) / 7);     /* 0x489168 .. 0x489290 */
    career_car *m = career_mine();
    book(BOOK_HUNT, sum, name), tally(won ? 1 : 8, sum, out);
    g_car_game.money += sum, g_car_game.special = 0, g_career_nnews = g_career_ended = 0;
    if (m)
        m->km += km;
    news(fox ? won ? T("You escaped the hunters", "Du bist den J\xe4gern entkommen") : T("The hunters have caught you", "Die J\xe4ger haben dich erwischt")
         : won ? T("The fox is caught", "Der Fuchs ist gefangen") : T("The fox has escaped", "Der Fuchs ist entkommen"));
    snprintf(s, sizeof s, T("Prize money: %s $", "Preisgeld: %s $"), career_money(a, sum));
    news(s);
    hire_due();
    place_clip(won ? 1 : 8, out);
    career_save();
}

/* ---- after the race ---- */
static void season_end(career_class *c)
{
    static const char *const key[4] = {"KeyRookie", "KeyAmateur", "KeyProfi", "KeyMeister"}, *const champion[3] = {"PremMeister", "ClassMeister", "BonsMeister"};
    career_game *g = &g_car_game;
    char s[96];
    int place = career_standing(0), all = (1 << 12) - 1, had = g->keys;
    if (g->sponsor >= 0) {
        career_sponsor o;
        career_offer(g->sponsor, &o);
        contract_bonus(c, &o, place);
    }
    g->tally[TALLY_SEASONS]++, g->tally[TALLY_TITLES] += place == 1;
    if (!c->best || c->league > c->best_league || (c->league == c->best_league && place < c->best))
        c->best = place, c->best_league = c->league;
    career_clip(place == 1 ? "MSchaftPlatz1" : place < 4 ? "MSchaftPlatz23" : place < 7 ? "MSchaftPlatz456" : "MSchaftPlatz78");
    snprintf(s, sizeof s, T("Season over: place %d in the championship", "Saison zu Ende: Platz %d in der Meisterschaft"), place);
    news(s);
    if (place < 4) {                                     /* 0x47db08 */
        g->keys |= 1 << (g_class * 4 + c->league);
        career_clip(key[c->league]);
        if (c->league < 3) {
            c->league++, career_answer("LigaAufstieg");
            news(T("You are promoted, and here is the key!", "Du steigst auf, und hier ist der Schl\xfcssel!"));
        } else {
            career_answer(champion[g_class]);
            news(T("You stay in the master league, and here is the key!", "Du bleibst in der Meister-Liga, und hier ist der Schl\xfcssel!"));
        }
        if (g->keys == all && had != all)
            career_clip("KlassenMeister"), career_clip("Spielziel"), career_clip("DankeEddi"), news(T("All twelve keys: you have won the game!", "Alle zw\xf6lf Schl\xfcssel: Du hast das Spiel gewonnen!"));
    } else if (place < 6)
        career_answer("LigaErhalt"), news(T("You stay in this league", "Du bleibst in dieser Liga"));
    else if (c->league > 0)
        c->league--, career_answer("LigaAbstieg"), news(T("You go down a league", "Du steigst ab"));
    else
        career_clip("KeinLigaAufstieg"), news(T("No promotion this time", "Diesmal kein Aufstieg"));
}

static const int g_score[8] = {10, 6, 4, 3, 2, 1, 0, 0};                   /* 0x488de2 */

/* 0x47c40c..0x47c4af: the player is taken out of every race that is left, the others drive them. Own: their places by lot,
 * and in a knock-out championship it counts as being out now. */
void career_season_end(void)
{
    career_class *c = &g_car_game.c[g_class];
    int k, i, t, order[7];
    g_career_nnews = g_career_ended = 0;
    if (c->ko & 1)
        c->out[0] = career_left(c);
    for (; !(c->ko & 1) && c->next < career_races(c); c->next++) {
        for (k = 0; k < 7; k++)
            order[k] = k + 1;
        for (k = 6; k > 0; k--)
            i = rand() % (k + 1), t = order[i], order[i] = order[k], order[k] = t;
        for (k = 0; k < 7; k++)
            c->points[order[k]] += g_score[k], c->grid[order[k]] = k + 1;
        c->grid[0] = 8;
        market_step();
    }
    season_end(c), season(g_class), g_career_ended = 1;
    career_save();
}

static const char *const league_factor[4] = {"FAKTORROOKIE", "FAKTORAMATEUR", "FAKTORPROFI", "FAKTORMEISTER"};
double career_prize(int l) { return constant(league_factor[l]); }

void career_done(const int place[8], const char *const name[8], int lap_points, int laps, int out, int km)
{
    career_game *g = &g_car_game;
    career_class *c = &g->c[g_class];
    career_car *m = career_mine();
    char s[96], a[24];
    int k, p = place[0], won, n = career_left(c), last = 0;
    int pot = (int)career_pot(laps, 0);
    market_step();
    g_career_nnews = g_career_ended = c->series = 0;
    won = out == 2 ? 0 : career_share(pot, lap_points, laps, n, g_class + 1);
    g->money += won, book(BOOK_PRIZE, won, career_track_title(c->plan[c->next].dir, c->plan[c->next].level)), tally(p, won, out);
    snprintf(s, sizeof s, T("Prize money: %s $, %d points", "Preisgeld: %s $, %d Punkte"), career_money(a, won), g_score[p - 1]);
    news(s);
    if (m)
        m->km += km;
    for (k = 0; k < 8; k++) {
        if (!place[k])
            continue;
        last = place[k] == n ? k : last;
        c->points[k] += g_score[place[k] - 1], c->grid[k] = place[k];
        snprintf(c->name[k], sizeof c->name[k], "%s", name[k]);
    }
    if (g->sponsor >= 0) {
        career_sponsor o;
        career_offer(g->sponsor, &o);
        c->placed += p <= o.place;                       /* 0x4963a2: by the place alone */
        k = p == 1 ? o.win : p < 4 ? o.second : p < 6 ? o.fourth : 0;
        g->money += k, book(BOOK_SPONSOR, k, o.name);
        if (k)
            snprintf(s, sizeof s, T("%s pays %s $", "%s zahlt %s $"), o.name, career_money(a, k)), news(s);
        contract_bonus(c, &o, career_standing(0));       /* 0x4964cf: as soon as both are reached */
    }
    hire_due();
    if (g_set.career_adapt) {                            /* own, switchable: first +10, 2 and 3 +4, 6 to 8 or last -8 of 100 of the league's span; the next race clamps it */
        char a2[8], b2[8], letter = "RAPM"[c->league];
        int span;
        snprintf(a2, sizeof a2, "GSMIN%c", letter), snprintf(b2, sizeof b2, "GSMAX%c", letter);
        span = (int)(constant(b2) - constant(a2));
        g->str[g_class] += span * (p == 1 ? 10 : p == n || p > 5 ? -8 : p < 4 ? 4 : 0) / 100;
    }
    if (c->ko & 1) {                                     /* 0x4687b9 */
        c->out[last] = n;
        snprintf(s, sizeof s, last ? T("%s is out of the championship", "%s fliegt aus der Meisterschaft") : "KNOCK OUT!", c->name[last]);
        news(s);
    }
    if (c->out[0] > 3)
        career_answer("KOGameOver");
    else
        place_clip(p, out);
    if (c->nnow < 16) {                                  /* the course of the season */
        career_race_done *r = &c->now[c->nnow++];
        snprintf(r->track, sizeof r->track, "%s", career_track_title(c->plan[c->next].dir, c->plan[c->next].level));
        r->place = out ? -p : p, r->points = c->points[0], r->standing = career_standing(0), r->prize = won;
    }
    if (c->next & 1)
        offer();
    if (++c->next >= career_races(c) || c->out[0])
        season_end(c), season(g_class), g_career_ended = 1;
    career_save();
}
