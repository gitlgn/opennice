/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - open reimplementation of N.I.C.E. 2 */
#define _CRT_SECURE_NO_WARNINGS
#define WIN32_LEAN_AND_MEAN
#include "ghost.h"
#include <windows.h>
#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void pattern(char *o, size_t size, const char *home, const char *level, int laps, const char *car)
{
    if (laps)
        snprintf(o, size, "%s\\ghosts\\%s %s %d.n2r", home, level, car, laps);
    else
        snprintf(o, size, "%s\\ghosts\\%s %s lap.n2r", home, level, car);
}

static int time_of(const char *name)
{
    int m, s, ms;
    return sscanf(name, "%d:%d.%d", &m, &s, &ms) == 3 && m >= 0 && m < 10000 && s >= 0 && s < 60 && ms >= 0 && ms < 1000 ? (m * 60 + s) * 1000 + ms : 0;
}

int ghost_find(const char *home, const char *level, int laps, const char *car, char *path)
{
    char pat[300], full[300], got[17], name[20];
    struct _finddata_t f;
    intptr_t h;
    int best = 0, seconds;
    if (path)
        *path = 0;
    pattern(pat, sizeof pat, home, level, laps, car ? car : "*");
    if (!home[0] || (h = _findfirst(pat, &f)) == -1)
        return 0;
    do {
        int ms;
        snprintf(full, sizeof full, "%s\\ghosts\\%s", home, f.name);
        if (!n2d_replay_head(full, got, &seconds, name) || _stricmp(got, level) || (ms = time_of(name)) == 0 || (best && ms >= best))
            continue;
        best = ms;
        if (path)
            snprintf(path, 300, "%s", full);
    } while (_findnext(h, &f) == 0);
    _findclose(h);
    return best;
}

n2d_replay *ghost_cut(const n2d_replay *r, int from, int to, int ms)
{
    n2d_replay *g;
    int i, n = to - from + 1;
    if (from < 0 || to >= r->nframes || n < 2 || (g = calloc(1, sizeof *g)) == NULL)
        return NULL;
    memcpy(g->track, r->track, sizeof g->track), memcpy(g->level, r->level, sizeof g->level);
    g->sky = r->sky, g->ncars = 1, g->nframes = n, g->rate = r->rate, g->driver[0] = r->driver[0];
    snprintf(g->driver[0].name, sizeof g->driver[0].name, "%d:%02d.%03d", ms / 60000, ms / 1000 % 60, ms % 1000);
    g->tick = malloc(sizeof *g->tick * (size_t)n), g->pose = malloc(sizeof *g->pose * (size_t)n);
    g->spark_at = calloc((size_t)n + 1, sizeof *g->spark_at), g->shot_at = calloc((size_t)n + 1, sizeof *g->shot_at);
    if (!g->tick || !g->pose || !g->spark_at || !g->shot_at) {
        n2d_replay_free(g);
        return NULL;
    }
    for (i = 0; i < n; i++)
        g->tick[i] = (uint32_t)i, g->pose[i] = r->pose[(size_t)(from + i) * r->ncars];
    return g;
}

int ghost_save(const char *home, int laps, const n2d_replay *g)
{
    char path[300], part[310];
    if (!home[0])
        return 0;
    snprintf(path, sizeof path, "%s\\ghosts", home);
    CreateDirectoryA(path, NULL);
    pattern(path, sizeof path, home, g->level, laps, g->driver[0].car);
    snprintf(part, sizeof part, "%s.new", path);         /* the old one stays until the new one is complete */
    return n2d_replay_save(part, g) && MoveFileExA(part, path, MOVEFILE_REPLACE_EXISTING);
}

n2d_replay *ghost_load(const char *path)
{
    size_t n;
    uint8_t *b = n2d_load_file(path, &n);
    n2d_replay *g = b ? n2d_replay_load(b, n) : NULL;
    free(b);
    return g;
}
