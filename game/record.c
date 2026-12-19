/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - open reimplementation of N.I.C.E. 2 */
#define _CRT_SECURE_NO_WARNINGS
#include "record.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static char g_file[300];
static lap_record *g_lap;                                /* sorted by time */
static int g_n;

static int by_time(const void *a, const void *b) { return ((const lap_record *)a)->ms - ((const lap_record *)b)->ms; }

static lap_record *find(const char *level, int back, const char *car)
{
    int i;
    for (i = 0; i < g_n; i++)
        if (!_stricmp(g_lap[i].level, level) && g_lap[i].back == back && (!car || !_stricmp(g_lap[i].car, car)))
            return &g_lap[i];
    return NULL;
}

static int put(const lap_record *r)                      /* keeps the better one */
{
    lap_record *o = find(r->level, r->back, r->car);
    if (o && o->ms <= r->ms)
        return 0;
    if (!o) {
        if ((o = realloc(g_lap, sizeof *o * (size_t)(g_n + 1))) == NULL)
            return 0;
        g_lap = o, o += g_n++;
    }
    *o = *r;
    qsort(g_lap, (size_t)g_n, sizeof *g_lap, by_time);
    return 1;
}

void record_load(const char *file)
{
    char line[200];
    FILE *f;
    snprintf(g_file, sizeof g_file, "%s", file);
    if ((f = fopen(file, "r")) == NULL)
        return;
    while (fgets(line, sizeof line, f)) {
        lap_record r = {0};
        if (sscanf(line, "%23[^;];%d;%31[^;];%d;%d;%11[0-9-]", r.level, &r.back, r.car, &r.ms, &r.weather, r.day) == 6 && r.ms > 0 && r.weather >= 0 && r.weather < 8)
            put(&r);
    }
    fclose(f);
}

static void save(void)                                   /* a new file first: a crash must not cost the old one */
{
    char part[310];
    FILE *f;
    int i, ok = 1;
    if (!g_file[0])
        return;
    snprintf(part, sizeof part, "%s.new", g_file);
    if ((f = fopen(part, "w")) == NULL)
        return;
    for (i = 0; i < g_n; i++)
        ok &= fprintf(f, "%s;%d;%s;%d;%d;%s\n", g_lap[i].level, g_lap[i].back, g_lap[i].car, g_lap[i].ms, g_lap[i].weather, g_lap[i].day) > 0;
    if (fclose(f) || !ok)
        return;
    remove(g_file);
    rename(part, g_file);
}

int record_add(const char *level, int back, const char *car, int ms, int weather)
{
    lap_record r = {0};
    time_t now = time(NULL);
    int old = record_best(level, back);
    snprintf(r.level, sizeof r.level, "%s", level), snprintf(r.car, sizeof r.car, "%s", car);
    r.back = back, r.ms = ms, r.weather = weather;
    strftime(r.day, sizeof r.day, "%Y-%m-%d", localtime(&now));
    if (ms <= 0 || !put(&r))
        return 0;
    save();
    return !old || ms < old ? 2 : 1;
}

int record_list(const char *level, int back, const lap_record **out, int most)
{
    int i, n = 0;
    for (i = 0; i < g_n && n < most; i++)
        if (!_stricmp(g_lap[i].level, level) && g_lap[i].back == back)
            out[n++] = &g_lap[i];
    return n;
}

int record_best(const char *level, int back)
{
    const lap_record *r = find(level, back, NULL);
    return r ? r->ms : 0;
}
