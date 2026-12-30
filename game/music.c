/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - the titles for the music in the race, see music.h */
#define _CRT_SECURE_NO_WARNINGS
#define WIN32_LEAN_AND_MEAN
#include "music.h"
#include "menu.h"
#include "audio.h"
#include "log.h"
#include "steam.h"
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

char g_music_dir[260];
static music_title g_title[96];
static int g_ntitle;
static char g_where[MUSIC_SOURCES][260];
static int g_looked;

static int playable(const char *name)
{
    static const char *const kind[] = {".wav", ".mp3", ".wma", ".m4a", ".aac", ".flac"};
    const char *dot = strrchr(name, '.');
    int i;
    for (i = 0; dot && i < (int)(sizeof kind / sizeof *kind); i++)
        if (!_stricmp(dot, kind[i]))
            return 1;
    return 0;
}

static int by_name(const void *a, const void *b) { return _stricmp(((const music_title *)a)->path, ((const music_title *)b)->path); }

static int add_folder(const char *dir, int source, int most)     /* how many were added */
{
    char pat[300];
    WIN32_FIND_DATAA f;
    HANDLE h;
    int first = g_ntitle, i;
    snprintf(pat, sizeof pat, "%s\\*", dir);
    if (!dir[0] || (h = FindFirstFileA(pat, &f)) == INVALID_HANDLE_VALUE)
        return 0;
    do {
        music_title *t = &g_title[g_ntitle];
        char *dot;
        if (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY || !playable(f.cFileName) || g_ntitle - first >= most || g_ntitle >= 96
            || strlen(dir) + strlen(f.cFileName) + 2 > sizeof t->path)
            continue;
        snprintf(t->path, sizeof t->path, "%s\\%s", dir, f.cFileName);
        snprintf(t->name, sizeof t->name, "%s", f.cFileName);
        if ((dot = strrchr(t->name, '.')) != NULL)
            *dot = 0;
        if (t->name[0] >= '0' && t->name[0] <= '9' && t->name[1] >= '0' && t->name[1] <= '9' && t->name[2] == ' ' && t->name[3])
            memmove(t->name, t->name + 3, strlen(t->name + 3) + 1);      /* "01 Track01" of the soundtracks */
        t->source = source;
        g_ntitle++;
    } while (FindNextFileA(h, &f));
    FindClose(h);
    qsort(g_title + first, (size_t)(g_ntitle - first), sizeof *g_title, by_name);
    for (i = first; i < g_ntitle; i++)
        g_title[i].index = i - first;
    if (g_ntitle > first)
        snprintf(g_where[source], sizeof *g_where, "%s", dir);
    return g_ntitle - first;
}

static int steam_music(int app, int source)              /* a soundtrack of Steam: its WAV folder, else MP3, else itself */
{
    char dir[260], path[300];
    int n;
    for (n = 0; steam_folder(app, "music", n, dir, sizeof dir); n++) {
        snprintf(path, sizeof path, "%s\\WAV", dir);
        if (add_folder(path, source, 32))
            return 1;
        snprintf(path, sizeof path, "%s\\MP3", dir);
        if (add_folder(path, source, 32) || add_folder(dir, source, 32))
            return 1;
    }
    return 0;
}

int music_find(const char *game_dir)
{
    char path[300];
    int i;
    g_ntitle = 0, g_looked = 1;
    memset(g_where, 0, sizeof g_where);
    snprintf(path, sizeof path, "%s\\Music", game_dir);
    if (!add_folder(path, MUSIC_N2, 32))
        steam_music(STEAM_MUSIC2, MUSIC_N2);                  /* "N.I.C.E. 2 Soundtrack" */
    steam_music(STEAM_MUSIC1, MUSIC_N1);                      /* "Have a N.I.C.E day! Soundtrack" */
    add_folder(g_music_dir, MUSIC_OWN, 64);
    for (i = 0; i < MUSIC_SOURCES; i++)
        log_line("music %d: %s", i, g_where[i][0] ? g_where[i] : "none");
    return g_ntitle;
}

int music_titles(const music_title **t) { *t = g_title; return g_ntitle; }
const char *music_where(int source) { return source >= 0 && source < MUSIC_SOURCES ? g_where[source] : ""; }

int music_on(const music_title *t)
{
    if (t->source == MUSIC_OWN)
        return g_set.ownmusic;
    return !(g_set.music_off[t->source] >> (t->index & 31) & 1);
}

void music_play(void)
{
    const char *list[96];
    int i, n = 0;
    if (!g_looked)
        music_find(g_game_dir);
    for (i = 0; i < g_ntitle; i++)
        if (music_on(&g_title[i]))
            list[n++] = g_title[i].path;
    audio_music(list, n);
}
