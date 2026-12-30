/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - the front end, see menu.h. Layout in units of 1/720 of the window height. */
#define _CRT_SECURE_NO_WARNINGS
#define WIN32_LEAN_AND_MEAN
#include "menu.h"
#include "career.h"
#include "lan.h"
#include "draw.h"
#include "audio.h"
#include "data.h"
#include "hdmake.h"
#include <windows.h>
#include <mmsystem.h>
#include <io.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "record.h"
#include "ghost.h"
#include "arcade.h"
#include "films.h"
#include "keymap.h"
#include "pads.h"
#include "version.h"
#include "tables.h"
#include "music.h"
#include "cheat.h"
#include "n1track.h"
#include "n1car.h"

menu_settings g_set = {0, 0, 0, 0, 3, 3, 80, 1, 0, 0, 4, 2, 1, 0, 50, 0, 0, 80, 100, 100, 0, 50, 1, 1, 1, 1, 1, 1, 1, 1, 1, 80, 1, 1, 0, 0, 0, 0, 1, 0, 0, 0, 180, 100, 0, 15, 1, 0, 0, 3, 1, 1, 0, 0, 0, 0, 1, 0, 1, 1, 2, 1, 1, {0, 0}, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, {0}, 0, 1, 0, 1, 0, 0, 0, 1, 0, 1, 1, 1};
int g_event, g_hunt, g_death;
char g_home[260];
float g_lap_km;

static float in_unit(float km)                           /* own: kilometres, or miles when the speed is shown in mph */
{
    return g_set.mph ? km * 0.62137f : km;
}

static const char *unit_name(void)
{
    return g_set.mph ? "mi" : "km";
}
menu_level *g_levels;
menu_car *g_cars;
int g_nlevels, g_ncars, g_nhidden;
char g_game_dir[260];

/* ---- settings file ---- */
static char g_file[300];
static const struct { const char *name; int *value, min, max; } setting[] = {
    {"track", &g_set.track, 0, 999}, {"car", &g_set.car, 0, 999}, {"paint", &g_set.paint, 0, 15}, {"weather", &g_set.weather, 0, 7},
    {"laps", &g_set.laps, 1, 24}, {"opponents", &g_set.opponents, 0, 7}, {"strength", &g_set.strength, 20, 120},
    {"damage", &g_set.damage, 0, 1}, {"items", &g_set.items, 0, 2}, {"arms1", &g_set.arms[0], 0, 22}, {"arms2", &g_set.arms[1], 0, 22}, {"arms3", &g_set.arms[2], 0, 22}, {"arms4", &g_set.arms[3], 0, 22}, {"arms5", &g_set.arms[4], 0, 22}, {"arms6", &g_set.arms[5], 0, 22}, {"arms7", &g_set.arms[6], 0, 22}, {"arms8", &g_set.arms[7], 0, 22}, {"hunt", &g_set.hunt, 0, 3}, {"fullscreen", &g_set.full, 0, 1}, {"scale", &g_set.scale, 2, 16},
    {"antialiasing", &g_set.aa, 0, 3}, {"vsync", &g_set.vsync, 0, 1}, {"fps", &g_set.fps, 0, 1}, {"menuvolume", &g_set.sounds, 0, 100},
    {"german", &g_set.german, 0, 1}, {"manualgears", &g_set.manual, 0, 1},
    {"effects", &g_set.effects, 0, 100}, {"othercars", &g_set.others, 0, 100}, {"tracksounds", &g_set.track_sounds, 0, 100},
    {"announcer", &g_set.speaker, 0, 1}, {"music", &g_set.music, 0, 100},
    {"map", &g_set.map, 0, 1}, {"mirror", &g_set.mirror, 0, 1}, {"names", &g_set.names, 0, 1}, {"arrows", &g_set.arrows, 0, 1},
    {"damagedisplay", &g_set.wear, 0, 1}, {"display", &g_set.display, 0, 1},
    {"shadows", &g_set.shadows, 0, 2}, {"corners", &g_set.corners, 0, 1}, {"glow", &g_set.glow, 0, 1}, {"rumble", &g_set.rumble, 0, 100}, {"wetroad", &g_set.wet, 0, 1}, {"lensflares", &g_set.flares, 0, 1},
    {"randomweather", &g_set.random, 0, 1}, {"reversed", &g_set.reverse, 0, 3}, {"field", &g_set.field, 0, 2}, {"adaptstrength", &g_set.adapt, 0, 1}, {"careeradapt", &g_set.career_adapt, 0, 1}, {"paidrepair", &g_set.paid_repair, 0, 1},
    {"opponentswait", &g_set.wait, 0, 1}, {"warmup", &g_set.warmup, 0, 1}, {"dents", &g_set.dents, 0, 1}, {"streetlamps", &g_set.streetlamps, 0, 1}, {"finecars", &g_set.fine, 0, 1}, {"nitro", &g_set.nitro, 0, 1}, {"solidtrees", &g_set.trees, 0, 1}, {"realisticpower", &g_set.realistic, 0, 1},
    {"gravity", &g_set.gravity, 100, 300}, {"grip", &g_set.grip, 20, 100}, {"nice1plain", &g_set.n1plain, 0, 1}, {"nice1weaponsoff", &g_set.n1arms_off, 0, 1}, {"nice1ground", &g_set.n1land, 0, 1}, {"nice1titles", &g_set.n1titles, 0, 1}, {"controller", &g_set.controller, 0, 4}, {"controllerid", &g_set.controller_id, 0, 0x7fffffff}, {"distance", &g_set.bykm, 0, 1}, {"km", &g_set.km, 5, 100},
    {"brakereverse", &g_set.brakeback, 0, 1}, {"mph", &g_set.mph, 0, 1},
    {"trialgoal", &g_set.goal, 0, 1}, {"triallaps", &g_set.triallaps, 1, 24}, {"ghost", &g_set.ghost, 0, 2}, {"clearghost", &g_set.clearghost, 0, 1},
    {"springs", &g_set.spring, -2, 2}, {"gearing", &g_set.gears, -2, 2}, {"tyres", &g_set.tyres, 0, 2},
    {"democars", &g_set.demo, 0, 1}, {"oldlook", &g_set.old, 0, 1}, {"hdr", &g_set.hdr, 0, 1}, {"atmosphere", &g_set.air, 0, 1}, {"volumetric", &g_set.vol, 0, 1}, {"nature", &g_set.nature, 0, 2}, {"motionblur", &g_set.blur, 0, 2}, {"calmedges", &g_set.calm, 0, 1}, {"eye", &g_set.eye, 0, 1}, {"grime", &g_set.grime, 0, 1}, {"spray", &g_set.spray, 0, 1}, {"heat", &g_set.heat, 0, 1}, {"film", &g_set.film, 0, 1}, {"relief", &g_set.relief, 0, 1}, {"hdtextures", &g_set.hdtex, 0, 1}, {"eddi", &g_set.eddi, 0, 2}, {"paintwork", &g_set.gloss, 0, 2},
    {"music2off", &g_set.music_off[0], 0, 0x7fffffff}, {"music1off", &g_set.music_off[1], 0, 0x7fffffff}, {"ownmusic", &g_set.ownmusic, 0, 1},
};
#define NSETTING (int)(sizeof setting / sizeof *setting)

int settings_put(const char *name, int n)
{
    int i;
    for (i = 0; i < NSETTING; i++)
        if (!strcmp(name, setting[i].name)) {
            *setting[i].value = n < setting[i].min ? setting[i].min : n > setting[i].max ? setting[i].max : n;
            return 1;
        }
    return bind_put(name, n);
}

void settings_load(const char *file)
{
    char line[400];
    FILE *f;
    snprintf(g_file, sizeof g_file, "%s", file);
    g_set.german = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_GERMAN;
    if ((f = fopen(g_file, "r")) == NULL)
        return;
    while (fgets(line, sizeof line, f)) {
        char *v = strchr(line, '=');
        line[strcspn(line, "\r\n")] = 0;
        if (!v)
            continue;
        *v++ = 0;
        if (!strcmp(line, "game"))
            snprintf(g_game_dir, sizeof g_game_dir, "%s", v);
        if (!strcmp(line, "musicdir"))
            snprintf(g_music_dir, sizeof g_music_dir, "%s", v);
        if (!strcmp(line, "nice1dir"))                   /* chosen in the menu; else found by itself (n1track.c) */
            n1_set_dir(v);
        settings_put(line, atoi(v));
    }
    fclose(f);
}

static int g_lent_on;
void settings_save(void)
{
    menu_settings now = g_set;                           /* the host's choice is not the player's own */
    int lent = g_lent_on;
    FILE *f = g_file[0] ? fopen(g_file, "w") : NULL;
    int i;
    if (!f)
        return;
    menu_lan_return();
    if (g_game_dir[0])
        fprintf(f, "game=%s\n", g_game_dir);
    if (g_music_dir[0])
        fprintf(f, "musicdir=%s\n", g_music_dir);
    if (n1_chosen())
        fprintf(f, "nice1dir=%s\n", n1_dir());
    for (i = 0; i < NSETTING; i++)
        fprintf(f, "%s=%d\n", setting[i].name, *setting[i].value);
    bind_save(f);
    fclose(f);
    if (lent)
        g_set = now, g_lent_on = 1;
}

/* ---- pictures and text ---- */
typedef struct { int tex; float u[256][4]; float adv[256], w[256], lead[256], height; } face;
static face g_text, g_title;
static int g_bar[5] = {-1, -1, -1, -1, -1}, g_big = -1, g_disc = -1;
static float g_wide = 1280, g_px = 1;                    /* window width in units; window pixels per unit */

#define CELL 64                                          /* font height in the glyph picture */
static int make_face(face *f, const char *file, const char *name)
{
    char path[300];
    BITMAPINFO bi = {0};
    uint8_t *px, *rgba;
    HDC dc = CreateCompatibleDC(NULL);
    HBITMAP bm;
    HFONT font;
    const int size = 1024;
    int c, x = 2, y = 2;
    snprintf(path, sizeof path, "%s\\FONTS\\%s", g_game_dir, file);
    AddFontResourceExA(path, FR_PRIVATE, NULL);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader, bi.bmiHeader.biWidth = size, bi.bmiHeader.biHeight = -size;
    bi.bmiHeader.biPlanes = 1, bi.bmiHeader.biBitCount = 32;
    bm = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void **)&px, NULL, 0);
    font = CreateFontA(CELL, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_PRECIS, 0, ANTIALIASED_QUALITY, 0, name);
    if (!bm || !font || (rgba = malloc((size_t)size * size * 4)) == NULL)
        return 0;
    SelectObject(dc, bm), SelectObject(dc, font);
    SetTextColor(dc, RGB(255, 255, 255)), SetBkMode(dc, TRANSPARENT);
    for (c = 32; c < 256; c++) {
        wchar_t wc;
        char ch = (char)c;
        ABC abc = {0};
        int w;
        MultiByteToWideChar(1252, 0, &ch, 1, &wc, 1);
        if (!GetCharABCWidthsW(dc, wc, wc, &abc))
            continue;
        w = (int)abc.abcB;
        if (x + w + 4 > size)
            x = 2, y += CELL + 4;
        if (y + CELL > size)
            break;
        TextOutW(dc, x - abc.abcA, y, &wc, 1);
        f->u[c][0] = (x - 1.0f) / size, f->u[c][1] = (float)y / size, f->u[c][2] = (x + w + 1.0f) / size, f->u[c][3] = (float)(y + CELL) / size;
        f->adv[c] = (abc.abcA + w + abc.abcC) / (float)CELL, f->w[c] = (w + 2) / (float)CELL, f->lead[c] = (abc.abcA - 1) / (float)CELL;
        x += w + 4;
    }
    GdiFlush();
    for (c = 0; c < size * size; c++)
        rgba[4 * c] = rgba[4 * c + 1] = rgba[4 * c + 2] = 255, rgba[4 * c + 3] = px[4 * c + 1];
    f->tex = draw_texture(rgba, size, size, 0);
    free(rgba);
    DeleteDC(dc), DeleteObject(bm), DeleteObject(font);
    return f->tex >= 0;
}

static int picture(const char *path)                     /* black = transparent */
{
    size_t n;
    uint8_t *b = n2d_load(path, &n);
    n2d_image im;
    int id = -1;
    if (b && n2d_tga(b, n, &im)) {
        id = draw_texture(im.rgba, im.w, im.h, 1);
        free(im.rgba);
    }
    free(b);
    return id;
}

static void box4(float x, float y, float w, float h, const float uv[4], int tex, const float *left, const float *right)   /* rgba at the sides */
{
    static const float all[4] = {0, 0, 1, 1};
    static const int corner[6] = {0, 1, 2, 0, 2, 3};
    draw_vertex v[6];
    int i;
    memset(v, 0, sizeof v);
    uv = uv ? uv : all;
    for (i = 0; i < 6; i++) {
        int c = corner[i], r = c == 1 || c == 2, d = c > 1;
        const float *k = r ? right : left;
        v[i].pos[0] = (x + (r ? w : 0)) * 2 / g_wide - 1, v[i].pos[1] = 1 - (y + (d ? h : 0)) / 360;
        v[i].uv[0] = uv[r ? 2 : 0], v[i].uv[1] = uv[d ? 3 : 1];
        memcpy(v[i].color, k, 12), v[i].a = k[3];
    }
    draw_ui(v, 6, tex);
}

static void box(float x, float y, float w, float h, int tex, float r, float g, float b, float a)
{
    float c[4] = {r, g, b, a};
    box4(x, y, w, h, NULL, tex, c, c);
}

static float text_width(const face *f, const char *s, float size)
{
    float w = 0;
    for (; *s; s++)
        w += f->adv[(uint8_t)*s] * size;
    return w;
}

static int g_edge;                                       /* text with a dark edge all around, for the displays in the race */

static void text_at(const face *f, float x, float y, float size, const char *s, const float *rgb, float a)
{
    static const float around[8][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}, {-0.7f, -0.7f}, {0.7f, -0.7f}, {-0.7f, 0.7f}, {0.7f, 0.7f}};
    const float thick = size > 60 ? 3 : 1.6f;
    const int passes = g_edge ? 9 : 2;
    static const int corner[6] = {0, 1, 2, 0, 2, 3};
    draw_vertex v[6 * 160];
    int pass, i, n;
    for (pass = 0; pass < passes; pass++) {              /* shadow or edge, then the text */
        const int last = pass == passes - 1;
        const char *p = s;
        float at = x + (last ? 0 : g_edge ? around[pass][0] * thick : size * 0.05f), top = y + (last ? 0 : g_edge ? around[pass][1] * thick : size * 0.06f);
        memset(v, 0, sizeof v);
        for (n = 0; *p && n < 6 * 160; p++) {
            int c = (uint8_t)*p;
            for (i = 0; i < 6; i++, n++) {
                int k = corner[i], r = k == 1 || k == 2, d = k > 1;
                v[n].pos[0] = (at + (f->lead[c] + (r ? f->w[c] : 0)) * size) * 2 / g_wide - 1;
                v[n].pos[1] = 1 - (top + (d ? size : 0)) / 360;
                v[n].uv[0] = f->u[c][r ? 2 : 0], v[n].uv[1] = f->u[c][d ? 3 : 1];
                if (last)
                    memcpy(v[n].color, rgb, 12);
                v[n].a = last ? a : g_edge ? a * 0.6f : a * 0.8f;
            }
            at += f->adv[c] * size;
        }
        draw_ui(v, n, f->tex);
    }
}

static const float white[3] = {1, 1, 1}, orange[3] = {1, 0.75f, 0}, cyan[3] = {0, 1, 1}, grey[3] = {0.52f, 0.52f, 0.52f};

/* ---- lists ---- */
static int by_title(const void *a, const void *b) { return _stricmp(((const menu_car *)a)->title, ((const menu_car *)b)->title); }

static void add_n1_levels(void);

static void find_levels(void)                            /* Strecken.txt: #folder, then level,title */
{
    size_t n;
    char *t = (char *)n2d_load("Strecken.txt", &n), *line, *next, dir[24] = "", *c;
    for (line = t; line && *line; line = next) {
        menu_level *l;
        if ((next = strpbrk(line, "\r\n")) != NULL)
            *next++ = 0;
        else
            next = line + strlen(line);
        if (*line == '#')
            snprintf(dir, sizeof dir, "%s", line + 1);
        else if ((c = strchr(line, ',')) != NULL && (l = realloc(g_levels, sizeof *l * (size_t)(g_nlevels + 1))) != NULL) {
            *c = 0;
            g_levels = l, l += g_nlevels++;
            snprintf(l->dir, sizeof l->dir, "%s", dir);
            snprintf(l->level, sizeof l->level, "%s", line);
            snprintf(l->title, sizeof l->title, "%s", c + 1);
        }
    }
    free(t);
    for (n = 0; (int)n < g_nlevels && _stricmp(g_levels[n].level, "Austria4"); n++)
        ;
    if ((int)n == g_nlevels && g_nlevels && (t = (char *)n2d_load("Austria\\Austria4.LVL", &n)) != NULL) {        /* see data.c, fourth() */
        menu_level *l = realloc(g_levels, sizeof *l * (size_t)(g_nlevels + 1));
        if (l) {
            g_levels = l, l += g_nlevels++, g_nhidden = 1;
            strcpy(l->dir, "Austria"), strcpy(l->level, "Austria4"), strcpy(l->title, "Alpine Grand Prix IV (Hidden)");
        }
        free(t);
    }
    add_n1_levels();
}

static void add_n1_levels(void)                          /* the tracks of N.I.C.E. 1, when its folder is there (n1track.c) */
{
    int n;
    for (n = 0; g_nlevels && n < N1_LEVELS; n++) {
        menu_level *l = realloc(g_levels, sizeof *l * (size_t)(g_nlevels + 1));
        if (!l)
            break;
        g_levels = l;
        if (n1_level(n, l[g_nlevels].dir, l[g_nlevels].level, l[g_nlevels].title))
            g_nlevels++, g_nhidden++;
    }
}

void menu_n1_folder(const char *dir)                     /* "" = the one found by itself; the lists of tracks and cars anew */
{
    char was[24] = "";
    int i;
    if (g_set.track < g_nlevels)
        snprintf(was, sizeof was, "%s", g_levels[g_set.track].level);
    n1_set_dir(dir);
    while (g_nlevels && !_strnicmp(g_levels[g_nlevels - 1].dir, "N1", 2))      /* they are the last ones */
        g_nlevels--, g_nhidden--;
    add_n1_levels();
    for (g_set.track = i = 0; i < g_nlevels; i++)
        g_set.track = !_stricmp(g_levels[i].level, was) ? i : g_set.track;
    menu_cars();
    settings_save();
}

static int add_car(const char *dir)
{
    const char *old = g_set.demo ? n2d_old_car(dir) : NULL;
    n2d_car info;
    menu_car *c;
    if (strlen(dir) >= sizeof c->dir || !n2d_car_load(dir, &info) || !info.npaints)
        return 1;
    if ((c = realloc(g_cars, sizeof *c * (size_t)(g_ncars + 1))) == NULL)
        return 0;
    g_cars = c, c += g_ncars++;
    memset(c, 0, sizeof *c);
    snprintf(c->dir, sizeof c->dir, "%s", dir);
    snprintf(c->title, sizeof c->title, "%s", info.title[0] ? info.title : dir);
    c->paints = info.npaints, c->klass = info.klass;     /* all: 8 for N2's cars, up to 24 for N.I.C.E. 1's */
    if (old && n2d_car_load(old, &info))
        c->old_paints = info.npaints, snprintf(c->old_title, sizeof c->old_title, "%s", info.title);
    return 1;
}

static void find_cars(void)
{
    char pat[300];
    struct _finddata_t f;
    intptr_t h;
    int n, i;
    snprintf(pat, sizeof pat, "%s\\Autos\\*", g_game_dir);
    if ((h = _findfirst(pat, &f)) == -1)
        return;
    do {
        if ((f.attrib & _A_SUBDIR) && f.name[0] != '.' && !add_car(f.name))
            break;
    } while (_findnext(h, &f) == 0);
    _findclose(h);
    if (g_set.demo && n2d_extra()[0])
        for (n = g_ncars, add_car("ford"), add_car("vw"); n < g_ncars; n++)
            g_cars[n].demo = 1;
    for (n = g_ncars, i = 0; i < n1_cars(); i++)         /* the cars of N.I.C.E. 1 (n1car.c): like the demo's, not in career or arcade */
        add_car(n1_car(i));
    for (; n < g_ncars; n++)
        g_cars[n].demo = 1;
    qsort(g_cars, (size_t)g_ncars, sizeof *g_cars, by_title);
}

static int old_ok(int car) { return g_set.demo && n2d_extra()[0] && g_cars[car].old_paints; }      /* the car has a look of the demo, and it is wanted */
int menu_paints(int car) { return g_set.old && old_ok(car) ? g_cars[car].old_paints : g_cars[car].paints; }
int menu_paint(int car, int paint) { return paint + (g_set.old && old_ok(car) ? OLD_PAINT : 0); }
int menu_paint_lot(int car, int paint)
{
    if (old_ok(car) && rand() % 2)
        return OLD_PAINT + paint % g_cars[car].old_paints;
    return paint % (g_cars[car].paints > 0 ? g_cars[car].paints : 1);
}

void menu_cars(void)
{
    char was[32] = "";
    int i;
    if (g_set.car < g_ncars)
        snprintf(was, sizeof was, "%s", g_cars[g_set.car].dir);
    g_ncars = 0;
    find_cars();
    for (g_set.car = i = 0; i < g_ncars; i++)
        g_set.car = !strcmp(g_cars[i].dir, was) ? i : g_set.car;
    if (g_ncars && g_set.paint >= menu_paints(g_set.car))
        g_set.paint = 0;
}

typedef struct { char path[260], title[80]; __time64_t when; int rank; } replay;
static replay *g_rec;
static int g_nrec, g_chosen;

static int newest(const void *a, const void *b)
{
    const replay *x = a, *y = b;
    return x->rank != y->rank ? x->rank - y->rank : (x->when < y->when) - (x->when > y->when);
}

static const char *track_title(const char *full);

static void add_replays(const char *dir, int rank, int deep)
{
    char pat[300];
    struct _finddata_t f;
    intptr_t h;
    snprintf(pat, sizeof pat, "%s\\%s\\*", g_game_dir, dir);
    if ((h = _findfirst(pat, &f)) == -1)
        return;
    do {
        const char *e = strrchr(f.name, '.');
        char sub[260];
        uint8_t *b;
        size_t n;
        replay *r;
        int i;
        if (f.name[0] == '.')
            continue;
        snprintf(sub, sizeof sub, "%s\\%s", dir, f.name);
        if (f.attrib & _A_SUBDIR) {
            if (deep > 0)
                add_replays(sub, rank, deep - 1);
            continue;
        }
        if (!e || _stricmp(e, ".rpy") || (b = n2d_load(sub, &n)) == NULL)
            continue;
        if (n > 0x58 && (r = realloc(g_rec, sizeof *r * (size_t)(g_nrec + 1))) != NULL) {
            uint32_t frames = b[0] | b[1] << 8 | b[2] << 16 | (uint32_t)b[3] << 24;
            char level[17] = "";
            const char *title = level;
            memcpy(level, b + 0x28, 16);
            for (i = 0; i < g_nlevels; i++)
                if (!_stricmp(g_levels[i].level, level))
                    title = track_title(b[0x38] ? strcat(level, "-m") : level);
            g_rec = r, r += g_nrec++;
            snprintf(r->path, sizeof r->path, "%s\\%s", g_game_dir, sub);
            snprintf(r->title, sizeof r->title, "%.*s  -  %s  %u:%02u", (int)(e - f.name), f.name, title, frames / 900, frames / 15 % 60);
            r->when = f.time_write, r->rank = rank;
        }
        free(b);
    } while (_findnext(h, &f) == 0);
    _findclose(h);
}

static const char *way_name(int way)                     /* as g_set.reverse */
{
    static const char *const en[] = {"normal", "reversed", "mirrored", "reversed and mirrored"}, *const de[] = {"normal", "r\xfc" "ckw\xe4rts", "gespiegelt", "r\xfc" "ckw\xe4rts und gespiegelt"};
    return (g_set.german ? de : en)[way & 3];
}

static const char *track_title(const char *full)         /* the name of a level as data.h says */
{
    static char t[80];
    char level[24];
    int i, back, mirrored;
    snprintf(level, sizeof level, "%s", full), mirrored = n2d_unmirror(level);
    for (back = 0; back < 2; back++)
        for (i = 0; i < g_nlevels; i++)
            if (!_stricmp(g_levels[i].level + back, level + back) && (!back || *level == 'R')) {
                snprintf(t, sizeof t, back || mirrored ? "%s (%s)" : "%s", g_levels[i].title, way_name(back + 2 * mirrored));
                return t;
            }
    return full;
}

static void add_saved(void)                              /* the races kept with this program */
{
    char pat[300];
    struct _finddata_t f;
    intptr_t h;
    snprintf(pat, sizeof pat, "%s\\replays\\*.n2r", g_home);
    if (!g_home[0] || (h = _findfirst(pat, &f)) == -1)
        return;
    do {
        char path[300], level[17], name[20];
        int seconds;
        replay *r;
        snprintf(path, sizeof path, "%s\\replays\\%s", g_home, f.name);
        if (strlen(path) >= sizeof r->path || !n2d_replay_head(path, level, &seconds, name) || (r = realloc(g_rec, sizeof *r * (size_t)(g_nrec + 1))) == NULL)
            continue;
        g_rec = r, r += g_nrec++;
        snprintf(r->path, sizeof r->path, "%s", path);
        snprintf(r->title, sizeof r->title, "%.*s  -  %s  %d:%02d", (int)(strlen(f.name) - 4), f.name, track_title(level), seconds / 60, seconds % 60);
        r->when = f.time_write, r->rank = 0;
    } while (_findnext(h, &f) == 0);
    _findclose(h);
}

static void find_replays(void)
{
    g_nrec = 0;
    add_saved();
    add_replays("Replays", 0, 0);
    add_replays("Ghosts", 1, 1);
    add_replays("Arcade\\Replays", 2, 0);
    add_replays("FahrKauf\\CarRepla", 3, 0);
    qsort(g_rec, (size_t)g_nrec, sizeof *g_rec, newest);
}

/* ---- screens ---- */
#define T(en, de) (g_set.german ? (de) : (en))
enum { ROW_OFF, ROW_INFO, ROW_GO, ROW_VALUE, ROW_TEXT };  /* the first two cannot be chosen; text: typed in */
static int g_new_per = 6, g_blank;                       /* races in a level of the new game; the name was just deleted */
enum { MENU_TABLE = 500, MENU_LIST };                     /* lists that concern only the menu */
#define FIXED(r) ((r).kind < ROW_GO)
typedef struct { int kind, go; const char *label, *help; int *value, min, max, step, does; char shown[64]; } row;
static row g_row[600];
static int g_nrow, g_screen, g_at, g_top, g_from[8], g_from_at[8], g_depth;
enum { GO_BACK = 100 };                                  /* below: a screen; above: GO_DO + action */
enum { GO_DO = 200, VISIBLE = 11 };
static const float row_y = 150, row_h = 43;
static int g_pin;                                        /* 1 = row 0 starts the race: it stands apart above the list and never scrolls */
#define ROWS (VISIBLE - g_pin)                           /* so many others fit; g_top counts from row g_pin on */
#define LIST_Y (row_y + g_pin * (row_h + 18))

static row *add(int kind, const char *label, const char *help)
{
    row *r = &g_row[g_nrow < 599 ? g_nrow++ : 599];
    memset(r, 0, sizeof *r);
    r->kind = kind, r->label = label, r->help = help;
    return r;
}
static void go(const char *label, int where, const char *help) { add(ROW_GO, label, help)->go = where; }
static row *value(const char *label, int *v, int min, int max, int step, int does, const char *help)
{
    row *r = add(ROW_VALUE, label, help);
    r->value = v, r->min = min, r->max = max, r->step = step, r->does = does;
    snprintf(r->shown, sizeof r->shown, "%d", *v);
    return r;
}
static void onoff(const char *label, int *v, int does, const char *help)
{
    snprintf(value(label, v, 0, 1, 1, does, help)->shown, 64, "%s", *v ? T("on", "an") : T("off", "aus"));
}
static void percent(const char *label, int *v, const char *help)
{
    strcat(value(label, v, 0, 100, 10, MENU_SOUND, help)->shown, " %");
}
static int g_sky, g_table;                               /* 8 = drawn by lot; the track whose records are shown */
int menu_laps(void)                                      /* 0x47eb10: the distance in whole laps */
{
    int n = g_set.bykm && g_lap_km > 0 ? (int)((float)g_set.km / g_lap_km + 0.5f) : g_set.laps;
    return n < 1 ? 1 : n > 24 ? 24 : n;
}
static const char *sky_name(int k)
{
    static const char *const en[] = {"day", "night", "rain", "snow", "fog", "evening", "morning", "rainy night", "random"};
    static const char *const de[] = {"Tag", "Nacht", "Regen", "Schnee", "Nebel", "Abend", "Morgen", "Regennacht", "Zufall"};
    return T(en, de)[k];
}
static void weather(void)
{
    g_sky = g_set.random ? 8 : g_set.weather;
    snprintf(value(T("Conditions", "Bedingungen"), &g_sky, 0, 8, 1, MENU_LOOK, T("Time of day and weather", "Tageszeit und Wetter"))->shown, 64, "%s",
             sky_name(g_sky));
}

static const char *level_name(int k)
{
    static const char *const en[] = {"Rookie", "Amateur", "Pro", "Master"}, *const de[] = {"Rookie", "Amateur", "Profi", "Meister"};
    return T(en, de)[k & 3];
}

static const char *class_name(int c), *league_name(int l);

static const char *title_of(int s)
{
    static char arc[48];
    switch (s) {
    case SCREEN_RACE: return T("Quick race", "Einzelrennen");
    case SCREEN_REPLAYS: return "Replays";
    case SCREEN_FILMS: return T("Eddi and the clips", "Eddi und die Filme");
    case SCREEN_SETTINGS: return T("Settings", "Einstellungen");
    case SCREEN_QUIT: return T("Quit?", "Beenden?");
    case SCREEN_PAUSE: case SCREEN_HALT: return "Pause";
    case SCREEN_RESULT: return T("Result", "Ergebnis");
    case SCREEN_FAILED: return T("No race", "Kein Rennen");
    case SCREEN_KEYS: return T("Controls", "Steuerung");
    case SCREEN_KEYBOARD: return T("Keyboard", "Tastatur");
    case SCREEN_MUSIC: return T("Music", "Musik");
    case SCREEN_STATS: return T("Statistics", "Statistik");
    case SCREEN_ACCOUNT: return T("Account", "Kontoauszug");
    case SCREEN_PAD: return "Gamepad";
    case SCREEN_CONTENT: return T("Found content", "Gefundene Inhalte");
    case SCREEN_SOUND: return T("Sound", "Ton");
    case SCREEN_DISPLAY: return T("Displays", "Anzeigen");
    case SCREEN_OPTIONS: return T("Race options", "Rennoptionen");
    case SCREEN_RECORDS: return T("Best laps", "Bestzeiten");
    case SCREEN_TRIAL: return T("Training and time attack", "Training und Zeitfahren");
    case SCREEN_TUNE: return T("Set-up", "Abstimmung");
    case SCREEN_LAN: return T("Multiplayer", "Mehrspieler");
    case SCREEN_LOBBY: return "Lobby";
    case SCREEN_SIGN: return T("New arcade game", "Neues Arcade-Spiel");
    case SCREEN_ARCADE: snprintf(arc, sizeof arc, "%s: %s", T("Arcade game", "Arcade-Spiel"), level_name(g_arc.level)); return arc;
    case SCREEN_PLACES: return T("Standings", "Platzierung");
    case SCREEN_FAME: return "Hall of Fame";
    case SCREEN_CARNEW: return T("New career", "Neue Karriere");
    case SCREEN_CAREER: {
        char a[16];
        snprintf(arc, sizeof arc, "%s: %s $", T("Career", "Karriere"), career_money(a, g_car_game.money));
        return arc;
    }
    case SCREEN_SHOP: return T("Workshop", "Werkstatt");
    case SCREEN_DEALER: return T("Car dealer", "Autohaus");
    case SCREEN_ARMS: return T("Weapons", "Waffen");
    case SCREEN_PICK: return T("Your weapons", "Deine Waffen");
    case SCREEN_SERIES: return T("Race series", "Rennserie");
    case SCREEN_SPONSOR: return "Sponsor";
    case SCREEN_HUNT: return career_hunt() > 1 ? "Shoot Out - Fox Hunting" : "Fox Hunting";
    case SCREEN_LADDER: return T("Career ladder", "Karriereleiter");
    case SCREEN_SEASON: snprintf(arc, sizeof arc, "%s %s", class_name(g_class), league_name(g_car_game.c[g_class].league)); return arc;
    }
    return N2_TITLE "  " N2_VERSION;
}

static int g_fresh;                                      /* a screen was opened: look for ghosts again */
static menu_result g_result[8];
static int g_nresult;
static char g_problem[160], g_note[3][80];
static int g_notes, g_saved;
void menu_note(const char *text) { if (g_notes < 3) snprintf(g_note[g_notes++], sizeof *g_note, "%s", text); }
void menu_saved(int how) { g_saved = how; }
void menu_results(const menu_result *r, int n, const char *problem)
{
    if (r)
        memcpy(g_result, r, sizeof *r * (size_t)(g_nresult = n < 8 ? n : 8));
    snprintf(g_problem, sizeof g_problem, "%s", problem ? problem : "");
    g_notes = g_saved = 0;
}

static char *clock_text(char *o, float s)                /* o: at least 24 characters */
{
    int t = (int)(s * 100 + 0.5f);
    snprintf(o, 24, "%d:%02d.%02d", t / 6000, t / 100 % 60, t % 100);
    return o;
}

static void info(const char *label, const char *text)
{
    snprintf(add(ROW_INFO, label, "")->shown, 64, "%s", text);
}

static void direction(int *v, int does, int most, int step)
{
    snprintf(value(T("Direction", "Richtung"), v, 0, most, step, does, T("Every track can be driven the other way round and with left and right exchanged", "Jede Strecke l\xe4sst sich auch andersherum und seitenverkehrt fahren"))->shown, 64, "%s",
             way_name(*v));
}

static void record_rows(void)                            /* the eight best and the way back fill the screen */
{
    static char label[8][48];
    const lap_record *r[8];
    static int back;
    int i, k, n;
    g_table = g_table < g_nlevels ? g_table : 0;
    snprintf(value(T("Track", "Strecke"), &g_table, 0, g_nlevels - 1, 1, MENU_TABLE, "")->shown, 64, "%s", g_levels[g_table].title);
    direction(&back, MENU_LIST, 3, 1);
    n = record_list(g_levels[g_table].level, back, r, 8);
    for (i = 0; i < n; i++) {
        char a[24];
        const char *car = r[i]->car;
        for (k = 0; k < g_ncars; k++)
            car = _stricmp(g_cars[k].dir, r[i]->car) ? car : g_cars[k].title;
        snprintf(label[i], sizeof label[i], "%d.   %s", i + 1, clock_text(a, r[i]->ms / 1000.0f));
        info(label[i], "");
        snprintf(g_row[g_nrow - 1].shown, 64, "%.28s   %s   %.2s.%.2s.%.4s", car, sky_name(r[i]->weather), r[i]->day + 8, r[i]->day + 5, r[i]->day);
    }
    if (!n)
        add(ROW_INFO, T("No lap times yet", "Noch keine Rundenzeiten"), "");
    go(T("Back", "Zur\xfc" "ck"), GO_BACK, T("Counted: races without weapons and nitro, with normal power, gravity and grip", "Es z\xe4hlen Rennen ohne Waffen und Nitro mit normaler Leistung, Schwerkraft und Haftung"));
}

static void start(const char *label, int does, const char *help, const char *shown)      /* always the first row */
{
    go(label, does, help), g_pin = 1;
    snprintf(g_row[g_nrow - 1].shown, 64, "%s", shown);
}

static int g_paint_all;                                  /* the paints of the final game, then those of the demo */
static void paint_row(void)
{
    const menu_car *c = &g_cars[g_set.car];
    int extra = old_ok(g_set.car) ? c->old_paints : 0, n = c->paints + extra;
    row *r;
    g_paint_all = g_set.old && extra ? c->paints + g_set.paint : g_set.paint;
    r = value(T("Paint", "Lackierung"), &g_paint_all, 0, n - 1, 1, MENU_CAR, extra ? T("The sponsors' colours, then the car as in the demo of 1998; it drives the same", "Farben der Sponsoren, danach das Auto wie in der Demo von 1998; es f\xe4hrt gleich")
                                                                      : T("The sponsors' colours", "Farben der Sponsoren"));
    snprintf(r->shown, 64, g_paint_all >= c->paints ? T("%d / %d   demo of 1998", "%d / %d   Demo von 1998") : "%d / %d", g_paint_all + 1, n);
}

static void car_rows(void)
{
    if (g_nlevels)
        snprintf(value(T("Track", "Strecke"), &g_set.track, 0, g_nlevels - 1, 1, MENU_TRACK, "")->shown, 64,
                 "%s", g_levels[g_set.track].title);
    direction(&g_set.reverse, MENU_TRACK, 3, 1);
    if (g_ncars) {
        const menu_car *c = &g_cars[g_set.car];
        snprintf(value(T("Car", "Auto"), &g_set.car, 0, g_ncars - 1, 1, MENU_CAR, T("All cars of the game", "Alle Autos des Spiels"))->shown, 64, c->old_paints ? "%.30s  (%.30s)" : "%s", c->title, c->old_title);
        paint_row();
    }
}

static void distance(void)
{
    if (g_set.bykm)
        snprintf(value(T("Distance", "Renndistanz"), &g_set.km, 5, 100, 5, 0, T("In whole laps; the race options change it back to laps", "In ganzen Runden; die Rennoptionen stellen auf Runden um"))->shown, 64,
                 menu_laps() == 1 ? T("%.*f %s  (%d lap)", "%.*f %s  (%d Runde)") : T("%.*f %s  (%d laps)", "%.*f %s  (%d Runden)"), g_set.mph, in_unit((float)g_set.km), unit_name(), menu_laps());
    else
        snprintf(value(T("Laps", "Runden"), &g_set.laps, 1, 24, 1, 0, T("The time before the first start line does not count as a lap", "Die Zeit bis zur ersten Startlinie z\xe4hlt nicht als Runde"))->shown, 64,
                 T("%d  (%.1f %s)", "%d  (%.1f %s)"), g_set.laps, in_unit(g_set.laps * g_lap_km), unit_name());
}

/* ---- the arcade game ---- */
int g_arc_race;
static int g_pick, g_pick_car, g_won[64], g_nwon;        /* which of the open races; which of the cars won so far */
static char g_news[2][96];
static int g_nnews, g_after, g_after_race;               /* what arcade_done said; the table is the one after a race */

static const char *car_title(const char *dir)
{
    int k;
    for (k = 0; k < g_ncars; k++)
        if (!_stricmp(g_cars[k].dir, dir))
            return g_cars[k].title;
    return dir;
}

void menu_arcade(void)                                   /* only what the game allows stays chosen */
{
    int open[3], n = arcade_open(open), i, k, c;
    g_pick = g_pick < n ? g_pick : 0;
    if (!n)
        return;
    g_arc_race = open[g_pick];
    for (i = 0; i < g_nlevels; i++)
        if (!strcmp(g_levels[i].dir, g_arc.plan[g_arc_race].dir) && !strcmp(g_levels[i].level, g_arc.plan[g_arc_race].level))
            g_set.track = i;
    g_set.weather = g_arc.plan[g_arc_race].weather, g_set.random = 0;
    if (g_arc.level < 3)                                 /* 0x40573d: mirrored from the second level on, reversed from the third, both in the last */
        g_set.reverse = g_arc.level == 0 ? 0 : g_arc.level == 1 || g_set.reverse == 3 ? g_set.reverse & 2 : g_set.reverse;
    g_set.strength = arcade_strength(g_set.strength);
    arcade_extra();
    for (g_nwon = 0, c = 0; c < 16; c++)                 /* class by class, the weakest first */
        for (i = 0; i < g_arc.ncars; i++)
            for (k = 0; k < g_ncars && g_arc.car[i].open && g_arc.car[i].klass == c; k++)
                if (!_stricmp(g_cars[k].dir, g_arc.car[i].car) && g_nwon < 64)
                    g_won[g_nwon++] = k;
    for (g_pick_car = -1, i = 0; i < g_nwon; i++)
        g_pick_car = g_won[i] == g_set.car ? i : g_pick_car;
    if (g_pick_car < 0 && g_nwon)
        g_pick_car = 0, g_set.car = g_won[0], g_set.paint = 0;
    if (g_set.paint >= menu_paints(g_set.car))
        g_set.paint = 0;
}

static void arcade_rows(void)
{
    static char label[2][40], help[96];
    char name[64];
    int open[3], n;
    menu_arcade();
    start(T("Start race", "Rennen starten"), GO_DO + MENU_ARCRACE, "", "");
    n = arcade_open(open);
    snprintf(label[0], sizeof label[0], T("Race %d of %d", "Rennen %d von %d"), g_arc.next + 1, g_arc.nplan);
    snprintf(value(label[0], &g_pick, 0, n - 1, 1, MENU_TRACK, T("You may choose among the next three races", "Du darfst unter den n\xe4" "chsten drei Rennen w\xe4hlen"))->shown, 64, "%.40s, %s", g_levels[g_set.track].title,
             sky_name(g_set.weather));
    if (g_arc.level >= 1)
        direction(&g_set.reverse, MENU_TRACK, g_arc.level == 3 ? 3 : 2, g_arc.level == 1 ? 2 : 1);
    snprintf(name, sizeof name, g_cars[g_set.car].old_paints ? "%.24s / %.24s" : "%s", g_cars[g_set.car].title, g_cars[g_set.car].old_title);
    snprintf(label[1], sizeof label[1], T("Car %d of %d", "Auto %d von %d"), g_pick_car + 1, g_nwon);
    snprintf(help, sizeof help, T("%d of %d cars won; places one to three bring new ones", "%d von %d Autos gewonnen; die Pl\xe4tze eins bis drei bringen neue"), g_nwon, g_arc.ncars);
    snprintf(value(label[1], &g_pick_car, 0, g_nwon - 1, 1, MENU_CAR, help)->shown, 64, T("%.40s  (class %d)", "%.40s  (Klasse %d)"), name, g_cars[g_set.car].klass);
    paint_row();
    snprintf(value(T("Opponents", "Gegner"), &g_arc.kind, 0, 1, 1, 0, T("Of your class: only cars that you have won already", "Deine Klasse: nur Autos, die du schon gewonnen hast"))->shown, 64, "%s", g_arc.kind ? T("your class", "deine Klasse") : T("the same car", "dasselbe Auto"));
    distance();
    go(T("Standings", "Platzierung"), SCREEN_PLACES, T("Points in this level; after its last race you need one of the first three places", "Punkte in diesem Level; nach dem letzten Rennen brauchst du Platz eins bis drei"));
    go(T("Race options", "Rennoptionen"), SCREEN_OPTIONS, T("Damage, nitro, driving physics; the level sets the opponents' least strength", "Schaden, Nitro, Fahrphysik; der Level bestimmt die Mindestst\xe4rke der Gegner"));
    go(T("New game", "Neues Spiel"), SCREEN_SIGN, T("The running game stays until you start the new one", "Das laufende Spiel bleibt, bis du das neue startest"));
    go(T("Back", "Zur\xfc" "ck"), GO_BACK, T("The game is saved after every race", "Das Spiel wird nach jedem Rennen gespeichert"));
}

static void sign_rows(void)
{
    if (!g_arc.name[0])
        snprintf(g_arc.name, sizeof g_arc.name, "%s", T("Player", "Spieler"));
    snprintf(add(ROW_TEXT, T("Your name", "Dein Name"), T("For the Hall of Fame", "F\xfcr die Hall of Fame"))->shown, 64, "%s%s", g_blank ? "" : g_arc.name, g_at == 0 ? "_" : "");
    snprintf(value(T("Races in a level", "Rennen pro Level"), &g_new_per, 3, 24, 1, 0, T("There are four levels", "Es gibt vier Level"))->shown, 64, T("%d  (%d altogether)", "%d  (insgesamt %d)"), g_new_per, 4 * g_new_per);
    go(T("Start the game", "Spiel starten"), GO_DO + MENU_ARCNEW, g_arc.on ? T("This ends the running game", "Damit endet das laufende Spiel") : T("Eight drivers, the same ones in every race", "Acht Fahrer, in jedem Rennen dieselben"));
    go(T("Back", "Zur\xfc" "ck"), GO_BACK, "");
}

static void place_rows(void)
{
    static char label[8][40];
    const arcade_driver *d = g_after_race ? g_table_after : g_arc.driver;
    int i, k;
    for (i = 1; i <= 8; i++)
        for (k = 0; k < 8; k++)
            if (d[k].standing == i) {
                snprintf(label[i - 1], sizeof label[i - 1], "%d.  %s", i, k ? d[k].name : g_arc.name);
                info(label[i - 1], "");
                snprintf(g_row[g_nrow - 1].shown, 64, T("%d points", "%d Punkte"), d[k].points);
                g_row[g_nrow - 1].does = !k;
            }
    if (!g_nrow)
        add(ROW_INFO, T("No race driven in this level yet", "In diesem Level noch kein Rennen gefahren"), "");
    for (i = 0; g_after_race && i < g_nnews; i++)
        add(ROW_INFO, g_news[i], "")->does = 1;
    if (!g_after_race)
        go(T("Back", "Zur\xfc" "ck"), GO_BACK, "");
    else if (g_arc.on)
        go(T("Next race", "N\xe4" "chstes Rennen"), GO_DO + MENU_ARCADE, "");
    else
        go(g_after & ARCADE_WON ? "Hall of Fame" : T("Main menu", "Hauptmen\xfc"), g_after & ARCADE_WON ? SCREEN_FAME : GO_DO + MENU_LEAVE, "");
}

void menu_after(int what, const int *fresh, int nfresh)
{
    g_after = what, g_after_race = 1, g_nnews = 0;
    if (what & ARCADE_OVER)
        snprintf(g_news[g_nnews++], sizeof *g_news, T("Game over: you needed place 3. Score: %d", "Game over: Platz 3 war n\xf6tig. Punkte insgesamt: %d"), g_arc.score);
    if (what & ARCADE_WON)
        snprintf(g_news[g_nnews++], sizeof *g_news, T("Done! You won the game with %d points", "Geschafft! Spiel gewonnen mit %d Punkten"), g_arc.score);
    if (what & ARCADE_UP)
        snprintf(g_news[g_nnews++], sizeof *g_news, T("You are promoted: %s", "Du bist aufgestiegen: %s"), level_name(g_arc.level));
    if (nfresh == 1)
        snprintf(g_news[g_nnews++], sizeof *g_news, T("New car: %s", "Neues Auto: %s"), car_title(g_arc.car[fresh[0]].car));
    else if (nfresh)
        snprintf(g_news[g_nnews++], sizeof *g_news, T("%d new cars: %s, %s%s", "%d neue Autos: %s, %s%s"), nfresh, car_title(g_arc.car[fresh[0]].car), car_title(g_arc.car[fresh[1]].car), nfresh > 2 ? " ..." : "");
}

static void fame_rows(void)
{
    static char label[10][40];
    int i;
    for (i = 0; i < 10; i++) {
        snprintf(label[i], sizeof label[i], "%d.  %s", i + 1, g_fame[i].name);
        info(label[i], "");
        snprintf(g_row[g_nrow - 1].shown, 64, T("%d points", "%d Punkte"), g_fame[i].score);
        g_row[g_nrow - 1].does = (g_after & ARCADE_WON) && g_fame[i].score == g_arc.score && !strcmp(g_fame[i].name, g_arc.name);
    }
    go(T("Back", "Zur\xfc" "ck"), GO_BACK, T("Finished arcade games", "Geschaffte Arcade-Spiele"));
}

#define DEATH_HELP T("With weapons from 8 s on; laps do not count, the last one who still drives wins", "Waffen ab 8 s; Runden z\xe4hlen nicht, es gewinnt, wer als Letzter noch f\xe4hrt")
#define HUNT_HELP T("The hunters start 15 s later; they win when the fox has lost the lead for 30 s", "Die J\xe4ger starten 15 s sp\xe4ter; sie gewinnen, wenn der Fuchs 30 s lang nicht vorne ist")
/* ---- the career ---- */
enum { DO_TIP = 388, DO_FILM /* row.min: which */, DO_TALK = 390 /* Eddi about the driver */, DO_BIND /* row.min: the action */, DO_BIND_DEFAULT, DO_REPAIR = 400, DO_NITRO, DO_SELL, DO_BUY, DO_SIGN, DO_PART /* + part */, DO_HIRE = 417, DO_TEST, DO_DROP, DO_ITEM /* + item */, DO_SELL_WEAPON_CAR = 460, DO_SLOT /* + place */ };      /* done here, not by the program */
static int g_own[16], g_nown, g_pick_own, g_new_races = 8, g_deal_class, g_deal, g_ndeal, g_offer, g_after_career;
static int g_dealer[128];                               /* car + 1024 * (used one + 1), 0 = new */
static int g_carinfo, g_league_choice, g_new_league, g_show_strength;   /* the career's cheats (menu_career_cheat) */
static int g_new_ko, g_ko, g_new_driver = -1, g_pick_driver, g_talk[32];  /* driver of each row of the standings */

static void driver_name(int d, char *out, int size)
{
    char a[24], b[32];
    career_about(d, "Vorname", a, sizeof a), career_about(d, "Nachname", b, sizeof b);
    snprintf(out, (size_t)size, "%s %s", a, b);
}

static void driver_row(int *v)
{
    driver_name(*v, value(T("Driver", "Fahrer"), v, 0, career_drivers() - 1, 1, 0, T("Your figure; it does not change how you drive", "Deine Figur; am Fahren \xe4ndert sie nichts"))->shown, 64);
}

static const char *class_name(int c) { static const char *const n[3] = {"Premium", "Classic", "Bonsai"}; return n[c]; }
static const char *league_name(int l)
{
    static const char *const en[] = {"Rookie", "Amateur", "Pro", "Master"}, *const de[] = {"Rookie", "Amateur", "Profi", "Meister"};
    return T(en, de)[l];
}

static int car_index(const char *dir)
{
    int k;
    for (k = 0; k < g_ncars; k++)
        if (!_stricmp(g_cars[k].dir, dir))
            return k;
    return -1;
}
int menu_car_index(const char *dir) { return car_index(dir); }

static const career_car *deal_used(int e) { return e >> 10 ? career_used(g_cars[e & 1023].dir, (e >> 10) - 1) : NULL; }
static int deal_price(int e) { return deal_used(e) ? career_used_price(deal_used(e)) : career_price(g_cars[e & 1023].dir); }
static int price_order(const void *a, const void *b) { return deal_price(*(const int *)a) - deal_price(*(const int *)b); }

static void deals(void)                                  /* what is sold in the chosen class, new and used, the cheapest first */
{
    static int was = -1;
    int i, k;
    for (g_ndeal = i = 0; i < g_ncars && g_ndeal < 128; i++)
        if (g_cars[i].klass == (g_deal_class < 3 ? g_deal_class + 1 : 9) && career_price(g_cars[i].dir) > 0) {
            g_dealer[g_ndeal++] = i;
            for (k = 0; k < career_used_count(g_cars[i].dir) && g_ndeal < 128; k++)
                g_dealer[g_ndeal++] = i + 1024 * (k + 1);
        }
    qsort(g_dealer, (size_t)g_ndeal, sizeof *g_dealer, price_order);
    g_deal = g_deal < g_ndeal ? g_deal : 0;
    if (g_ndeal && (g_set.car != (g_dealer[g_deal] & 1023) || was != g_dealer[g_deal]))
        g_set.car = g_dealer[g_deal] & 1023, g_set.paint = deal_used(g_dealer[g_deal]) ? deal_used(g_dealer[g_deal])->paint % menu_paints(g_set.car) : 0;
    was = g_ndeal ? g_dealer[g_deal] : -1;
}

void menu_career(void)
{
    const career_class *c = &g_car_game.c[g_class];
    const career_race *r = &c->plan[c->next];
    const career_car *m;
    int i, k;
    for (i = 0; i < g_nlevels; i++)
        if (!strcmp(g_levels[i].dir, r->dir) && !strcmp(g_levels[i].level, r->level))
            g_set.track = i;
    g_set.weather = r->weather, g_set.random = g_set.reverse = 0;
    for (g_nown = g_pick_own = i = 0; i < g_car_game.ncar; i++)
        if ((k = car_index(g_car_game.car[i].car)) >= 0 && g_cars[k].klass == g_class + 1) {
            g_pick_own = g_car_game.use[g_class] == i ? g_nown : g_pick_own;
            g_own[g_nown++] = i;
        }
    if (g_nown)
        g_car_game.use[g_class] = g_own[g_pick_own];
    if ((m = career_mine()) != NULL && (k = car_index(m->car)) >= 0)
        g_set.car = k, g_set.paint = m->paint < menu_paints(k) ? m->paint : 0;
}

int menu_special(void)
{
    char name[40];
    const career_race *r = &g_car_game.where;
    int i, klass = 0;
    if (!career_special(name, sizeof name, &klass))
        return 0;
    for (i = 0; i < g_nlevels; i++)
        if (!strcmp(g_levels[i].dir, r->dir) && !strcmp(g_levels[i].level, r->level))
            g_set.track = i;
    g_set.weather = r->weather, g_set.random = g_set.reverse = 0;
    return klass;
}

void menu_new_career(void) { career_new(g_new_races, g_new_driver, g_new_ko, g_new_league); }
int menu_screen(void) { return g_screen; }

void menu_career_cheat(int word)                          /* the career's cheat words (cheat.c), each typed on its screen */
{
    static const char *const en[CAREER_WORDS] = {"car info", "choice of the league", "+250,000 $", "the car fully tuned", "every class one league up", "the car fully tuned", "the opponents' strengths"};
    static const char *const de[CAREER_WORDS] = {"Auto-Info", "Wahl der Liga", "+250.000 $", "das Auto voll getunt", "jede Klasse eine Liga h\xf6her", "das Auto voll getunt", "die St\xe4rken der Gegner"};
    if (word < 0 || word >= CAREER_WORDS)
        return;
    if (word == CAREER_CARINFO)
        g_carinfo = !g_carinfo;
    else if (word == CAREER_CLEMENTINE)
        g_league_choice = 1;
    else if (word == CAREER_MCCOY)
        g_show_strength = !g_show_strength;
    else if (word == CAREER_LISELOTTE && g_screen == SCREEN_ARMS)
        career_cheat(CAREER_LISELOTTE + 100);
    else
        career_cheat(word);
    cheat_say(T(en, de)[word]);
    g_fresh = 1;
}
void menu_after_career(void) { g_after_career = 1; }

static void money_row(void)
{
    char a[16];
    info(T("Money", "Konto"), "");
    snprintf(g_row[g_nrow - 1].shown, 64, "%s $", career_money(a, g_car_game.money));
    g_row[g_nrow - 1].does = 1;
}

static const char *mode_name(int ko)
{
    static const char *const en[] = {"points", "knock-out: the last one is out", "points, with weapons", "knock-out, with weapons"};
    static const char *const de[] = {"Punkte", "Knock Out: der Letzte fliegt raus", "Punkte, mit Waffen", "Knock Out, mit Waffen"};
    return T(en, de)[ko & 3];
}
#define KO_HELP T("Seven races, after each the last one leaves the championship; 1 to 3 go up", "Sieben Rennen, nach jedem ist der Letzte drau\xdf" "en; Platz 1 bis 3 steigt auf")

#define ARMS_HELP T("Everybody may shoot from 15 s after the start, with the weapons he has bought", "Ab 15 s nach dem Start darf geschossen werden, mit den Waffen, die man gekauft hat")

static void career_new_rows(void)
{
    if (g_new_driver < 0)
        g_new_driver = g_car_game.on ? g_car_game.driver : rand() % career_drivers();
    driver_row(&g_new_driver);
    snprintf(value(T("Races in a season", "Rennen pro Saison"), &g_new_races, 4, 16, 1, 0, T("For each of the three championships", "F\xfcr jede der drei Meisterschaften"))->shown, 64, "%d", g_new_races);
    snprintf(value(T("Championship", "Meisterschaft"), &g_new_ko, 0, 3, 1, MENU_LIST, g_new_ko & 2 ? ARMS_HELP : g_new_ko ? KO_HELP : T("All drivers stay to the end; you can change this for every season in the standings", "Alle fahren bis zum Schluss; in der Tabelle l\xe4sst sich das f\xfcr jede Saison \xe4ndern"))->shown, 64, "%s", mode_name(g_new_ko));
    if (g_new_ko & 1)
        snprintf(g_row[g_nrow - 2].shown, 64, "7");
    if (g_league_choice) {                               /* cheat CLEMENTINE (0x4bd151): the button SubD-LigaSwitch, all classes start in the league chosen (0x4bd412) */
        static const char *const en[4] = {"Rookie", "Amateur", "Pro", "Master"}, *const de[4] = {"Rookie", "Amateur", "Profi", "Meister"};
        snprintf(value(T("League", "Liga"), &g_new_league, 0, 3, 1, 0, T("Where all three classes start", "Wo alle drei Klassen beginnen"))->shown, 64, "%s", T(en, de)[g_new_league]);
    }
    go(T("Start the career", "Karriere starten"), GO_DO + MENU_CARNEW, g_car_game.on ? T("This ends the running career!", "Damit endet die laufende Karriere!") : T("Goal: win all twelve keys, four in each class of cars", "Ziel: alle zw\xf6lf Schl\xfcssel, vier in jeder Fahrzeugklasse"));
    go(T("Back", "Zur\xfc" "ck"), GO_BACK, "");
}

static int key_count(void)
{
    int k, n = 0;
    for (k = 0; k < 12; k++)
        n += g_car_game.keys >> k & 1;
    return n;
}

static int g_sure_end = -1;                              /* row of "End the season" after the first Enter */

static void career_rows(void)
{
    static char race[40], help[2][120], end[120];
    const career_class *c = &g_car_game.c[g_class];
    const career_car *m;
    char a[16], text[64];
    int k, keys = key_count();
    menu_career();
    m = career_mine();
    snprintf(race, sizeof race, T("Start race %d", "Rennen %d starten"), c->next + 1);
    if (c->ko & 1)
        snprintf(help[1], sizeof help[1], T("Race %d of 7, knock-out: the last of the %d drivers is out of the championship", "Rennen %d von 7, Knock Out: der Letzte der %d Fahrer fliegt aus der Meisterschaft"), c->next + 1, career_left(c));
    else
        snprintf(help[1], sizeof help[1], T("Race %d of %d in this season", "Rennen %d von %d in dieser Saison"), c->next + 1, career_races(c));
    snprintf(text, sizeof text, "%.40s, %s", g_levels[g_set.track].title, sky_name(g_set.weather));
    if (m)
        start(race, GO_DO + MENU_CARRACE, help[1], text);
    else
        start(race, SCREEN_DEALER, T("Without a car of this class there is no race; Enter leads to the dealer", "Ohne Auto dieser Klasse gibt es kein Rennen; Enter f\xfchrt ins Autohaus"), T("buy a car first", "erst Auto kaufen"));
    snprintf(help[0], sizeof help[0], T("Place %d with %d points. Places 1 to 3 go up a league and win a key; you have %d of 12", "Platz %d mit %d Punkten. Platz 1 bis 3 steigt auf und gewinnt einen Schl\xfcssel; du hast %d von 12"),
             career_standing(0), c->points[0], keys);
    snprintf(value(T("Championship", "Meisterschaft"), &g_class, 0, 2, 1, MENU_TRACK, help[0])->shown, 64, "%s,  %s", class_name(g_class), league_name(c->league));
    g_pick_driver = g_car_game.driver;
    if (m) {
        row *r;
        distance();
        r = value(T("Car", "Auto"), &g_pick_own, 0, g_nown - 1, 1, MENU_CAR, T("Your cars of this class", "Deine Autos dieser Klasse"));
        snprintf(r->shown, 64, "%.48s", g_cars[g_set.car].title);
        go(T("Workshop", "Werkstatt"), SCREEN_SHOP, T("Repair, tune or sell this car", "Dieses Auto reparieren, tunen oder verkaufen"));
        k = career_repair_cost(m);
        if (k)
            snprintf(text, sizeof text, T("repair: %s $", "Reparatur: %s $"), career_money(a, k));
        if (m->hired)
            snprintf(text, sizeof text, "%s", T("hired, the firm repairs it", "gemietet, die Firma repariert es"));
        snprintf(g_row[g_nrow - 1].shown, 64, "%s", k || m->hired ? text : T("car is in order", "Auto ist in Ordnung"));
    }
    if (c->ko & 2 || career_hunt() > 1) {                /* own: only where they are used, this championship or the fox hunt on offer */
    go(T("Weapons", "Waffen"), SCREEN_ARMS, T("They stay yours in every car; used in championships with weapons and in the Shoot Out", "Sie geh\xf6ren dir in jedem Auto; gebraucht in Meisterschaften mit Waffen und im Shoot Out"));
    snprintf(g_row[g_nrow - 1].shown, 64, career_armed() ? T("%d of 8", "%d von 8") : T("none yet", "noch keine"), career_armed());
    }
    go(T("Car dealer", "Autohaus"), SCREEN_DEALER, m ? T("Buy another car", "Ein weiteres Auto kaufen") : T("Buy a car", "Ein Auto kaufen"));
    if ((k = career_special(text, 40, &keys)) > 0 && (m || !career_hunt())) {
        if (career_hunt())
            go(T("Special race", "Sonderrennen"), SCREEN_HUNT, T("Fox hunting with your own car; no points, only money", "Fuchsjagd mit deinem eigenen Auto; keine Punkte, nur Geld"));
        else if (career_death())
            go(T("Special race", "Sonderrennen"), GO_DO + MENU_SPECIAL, career_weapon_car() ? T("With your weapon car; the last one who still drives wins. No points, only money", "Mit deinem Waffen-Auto; es gewinnt, wer als Letzter noch f\xe4hrt. Keine Punkte, nur Geld")
               : T("With a lent, armed car; the last one who still drives wins. Only money, no points", "Mit einem bewaffneten Leihwagen; es gewinnt, wer als Letzter noch f\xe4hrt. Nur Geld, keine Punkte"));
        else
            go(T("Special race", "Sonderrennen"), GO_DO + MENU_SPECIAL, T("With a car that is lent to you; no points, only money. Drive it or leave it", "Mit einem Leihwagen; keine Punkte, nur Geld. Fahren oder einfach liegen lassen"));
        snprintf(g_row[g_nrow - 1].shown, 64, T("%.30s,  %s $", "%.30s,  %s $"), text, career_money(a, k));
    }
    if (m && !c->series) {
        go(T("Race series", "Rennserie"), SCREEN_SERIES, T("One race outside the championship before each of its races: no points, only money", "Vor jedem Meisterschaftsrennen ein Rennen au\xdf" "erhalb der Meisterschaft: keine Punkte, nur Geld"));
        snprintf(g_row[g_nrow - 1].shown, 64, T("up to %s $", "bis zu %s $"), career_money(a, (career_track(g_levels[g_set.track].level, g_set.reverse), (int)(career_pot(menu_laps(), 1) * 8 / 36))));
    } else if (m)
        info(T("Race series", "Rennserie"), T("again after the next race", "wieder nach dem n\xe4" "chsten Rennen"));
    driver_row(&g_pick_driver);
    go("Sponsor", SCREEN_SPONSOR, T("Pays for good places", "Zahlt f\xfcr gute Pl\xe4tze"));
    if (g_car_game.sponsor >= 0) {
        career_sponsor s;
        career_offer(g_car_game.sponsor, &s);
        snprintf(g_row[g_nrow - 1].shown, 64, "%s", s.name);
    } else
        snprintf(g_row[g_nrow - 1].shown, 64, "%s", T("none yet", "noch keiner"));
    go(T("Standings", "Tabelle"), SCREEN_SEASON, T("All eight drivers of this championship", "Alle acht Fahrer dieser Meisterschaft"));
    go(T("Statistics", "Statistik"), SCREEN_STATS, T("Your races so far, the course of the season and the account", "Deine Rennen bisher, der Verlauf der Saison und der Kontoauszug"));
    go(T("Career ladder", "Karriereleiter"), SCREEN_LADDER, T("All leagues and keys at a glance", "Alle Ligen und Schl\xfcssel auf einen Blick"));
    snprintf(g_row[g_nrow - 1].shown, 64, T("%d of 12 keys", "%d von 12 Schl\xfcsseln"), key_count());
    if (g_at != g_sure_end)
        g_sure_end = -1;
    if (c->next && c->next < career_races(c)) {          /* 0x47c3a0; own: not before the first race, and a second Enter in place of the question */
        snprintf(end, sizeof end, T("The last %d races of the season take place without you: no more points or prize money", "Die letzten %d Rennen der Saison finden ohne dich statt: keine Punkte und kein Preisgeld mehr"), career_races(c) - c->next);
        go(T("End the season", "Saison beenden"), GO_DO + MENU_SEASONEND, end);
        snprintf(g_row[g_nrow - 1].shown, 64, "%s", g_sure_end == g_nrow - 1 ? T("once more: really end it", "noch einmal: wirklich beenden") : "");
    }
    go(T("New career", "Neue Karriere"), SCREEN_CARNEW, T("The running one stays until you start the new one", "Die laufende bleibt, bis du die neue startest"));
    go(T("Back", "Zur\xfc" "ck"), GO_BACK, T("The career is saved by itself", "Die Karriere wird von selbst gespeichert"));
}

static void shop_rows(void)
{
    static const char *const en[PARTS] = {"Engine", "Tyres", "Brakes", "Suspension", "Body"}, *const de[PARTS] = {"Motor", "Reifen", "Bremsen", "Fahrwerk", "Karosserie"};
    static const char *const en2[PARTS] = {"More power", "More grip", "Shorter braking", "Slides less", "Less damage from hits"},
                             *const de2[PARTS] = {"Mehr Leistung", "Mehr Haftung", "K\xfcrzerer Bremsweg", "Rutscht weniger", "Weniger Schaden bei Treffern"};
    const career_car *m;
    char a[16];
    int k, cost;
    menu_career();
    if ((m = career_mine()) == NULL) {
        go(T("Back", "Zur\xfc" "ck"), GO_BACK, "");
        return;
    }
    money_row();
    info(T("Car", "Auto"), g_cars[g_set.car].title);
    if (m->hired) {
        go(T("Set-up", "Abstimmung"), SCREEN_TUNE, T("Springs, gears and tyres", "Fahrwerk, Getriebe und Reifen"));
        go(T("Give it back", "Zur\xfc" "ckgeben"), DO_SELL, T("Costs nothing", "Kostet nichts"));
        go(T("Back", "Zur\xfc" "ck"), GO_BACK, T("A hired car cannot be tuned; the firm repairs it", "Ein Mietauto l\xe4sst sich nicht tunen; die Firma repariert es"));
        return;
    }
    cost = career_repair_cost(m);
    if (cost)
        go(T("Repair", "Reparieren"), DO_REPAIR, T("Damage stays until it is repaired", "Sch\xe4" "den bleiben, bis sie repariert sind"));
    else
        info(T("Repair", "Reparieren"), T("nothing to do", "nichts zu tun"));
    if (cost)
        snprintf(g_row[g_nrow - 1].shown, 64, "%s $", career_money(a, cost));
    for (k = 0; k < PARTS; k++)
        if ((cost = career_part_cost(m, k)) > 0) {
            go(T(en, de)[k], DO_PART + k, T(en2, de2)[k]);
            snprintf(g_row[g_nrow - 1].shown, 64, T("level %d of 5,  next: %s $", "Stufe %d von 5,  n\xe4" "chste: %s $"), m->part[k], career_money(a, cost));
        } else
            info(T(en, de)[k], T("level 5 of 5", "Stufe 5 von 5"));
    if ((cost = career_set_cost(m)) > 0) {
        go(T("Complete set", "Komplettset"), DO_PART + 8, T("Every part one level up at once, for the sum of their prices", "Alle Teile auf einmal eine Stufe h\xf6her, zur Summe ihrer Preise"));
        snprintf(g_row[g_nrow - 1].shown, 64, "%s $", career_money(a, cost));
    }
    if (m->nitro)
        info("Nitro", T("built in", "eingebaut"));
    else {
        go("Nitro", DO_NITRO, T("Three times the power; the opponents have it then, too", "Dreifache Kraft; die Gegner haben es dann auch"));
        snprintf(g_row[g_nrow - 1].shown, 64, "%s $", career_money(a, career_nitro_cost(m)));
    }
    go(T("Set-up", "Abstimmung"), SCREEN_TUNE, T("Springs, gears and tyres", "Fahrwerk, Getriebe und Reifen"));
    go(T("Sell the car", "Auto verkaufen"), DO_SELL, T("Enter sells it at once", "Enter verkauft es sofort"));
    snprintf(g_row[g_nrow - 1].shown, 64, "%s $", career_money(a, career_worth(m)));
    go(T("Back", "Zur\xfc" "ck"), GO_BACK, "");
}

static int g_edit_set;                                   /* the set shown on the weapons' screen */
static void pick_rows(void)                              /* own: the eight weapons of a race (option "eight chosen") */
{
    static int was[8];
    static char label[8][24];
    career_item t;
    int k;
    for (k = 0; k < 8; k++) {
        int *a = &g_set.arms[k], step = *a < was[k] ? -1 : 1, i, taken = 1;
        while (*a > 0 && taken) {                        /* numbers without a weapon and those chosen already are passed over the way it was going */
            for (i = 0, taken = !career_goods(*a - 1, &t); i < 8 && !taken; i++)
                taken = i != k && g_set.arms[i] == *a;
            if (taken)
                *a = *a + step > 22 ? 0 : *a + step;
        }
        was[k] = *a;
        snprintf(label[k], sizeof label[k], T("Weapon %d", "Waffe %d"), k + 1);
        snprintf(value(label[k], a, 0, 22, 1, MENU_LIST, T("Comes fully loaded", "Kommt voll geladen"))->shown, 64, "%.40s",
                 *a && career_goods(*a - 1, &t) ? t.name : "-");
    }
    go(T("Back", "Zur\xfc" "ck"), GO_BACK, "");
}
static void arms_rows(void)                               /* no sale of weapons: the shop of n2_std has none */
{
    static char name[22][40], help[22][130];
    career_item t;
    char a[16];
    int i, n = career_armed(), has, cost;
    static char slot[8][40];
    money_row();
    snprintf(value(T("Set for the races", "Set f\xfcr die Rennen"), &g_car_game.active, 0, 2, 1, 0, T("The weapons of this set come along; the others wait", "Die Waffen dieses Sets fahren mit; die anderen warten"))->shown, 64, "%d", g_car_game.active + 1);
    snprintf(value(T("Set shown", "Set anzeigen"), &g_edit_set, 0, 2, 1, 0, T("Fill its eight places with what you bought", "Seine acht Pl\xe4tze mit Gekauftem f\xfcllen"))->shown, 64, "%d%s", g_edit_set + 1, g_edit_set == g_car_game.active ? T("  (for the races)", "  (f\xfcr die Rennen)") : "");
    for (i = 0; i < 8; i++) {
        int it = g_car_game.set[g_edit_set][i];
        snprintf(slot[i], sizeof slot[i], T("Place %d", "Platz %d"), i + 1);
        go(slot[i], DO_SLOT + i, n ? T("Swaps the weapon in this place", "Wechselt die Waffe auf diesem Platz") : T("Buy weapons first", "Erst Waffen kaufen"));
        if (it && career_goods(it - 1, &t))
            snprintf(g_row[g_nrow - 1].shown, 64, "%.30s  %d", t.name, g_car_game.item[it - 1] - 1);
        else
            snprintf(g_row[g_nrow - 1].shown, 64, "-");
    }
    for (i = 0; i < 22; i++) {
        if (!career_goods(i, &t))
            continue;
        has = g_car_game.item[i], cost = career_load_cost(i);
        snprintf(name[i], sizeof name[i], "%.22s", strlen(t.name) > 19 && strrchr(t.name, ' ') ? strrchr(t.name, ' ') + 1 : t.name);
        if (!has) {
            snprintf(help[i], sizeof help[i], T("Comes with %d shots; a new one costs %s $", "Kommt mit %d Ladungen; eine neue kostet %s $"), t.full, career_money(a, t.ammo));
            go(name[i], DO_ITEM + i, help[i]);
            snprintf(g_row[g_nrow - 1].shown, 64, T("buy: %s $", "kaufen: %s $"), career_money(a, t.price));
        } else if (has <= t.full) {
            go(name[i], DO_ITEM + i, T("Fills it up as far as the money goes", "F\xfcllt auf, soweit das Geld reicht"));
            snprintf(g_row[g_nrow - 1].shown, 64, T("yours, %d of %d,  fill up: %s $", "deins, %d von %d,  auff\xfcllen: %s $"), has - 1, t.full, career_money(a, cost));
        } else {
            go(name[i], DO_ITEM + i, T("Nothing to do", "Nichts zu tun"));
            snprintf(g_row[g_nrow - 1].shown, 64, T("yours, %d of %d", "deins, %d von %d"), has - 1, t.full);
        }
        g_row[g_nrow - 1].does = has > 0;
    }
    go(T("Back", "Zur\xfc" "ck"), GO_BACK, "");
}

static void dealer_rows(void)
{
    static char label[24];
    char a[16];
    const char *car = "";
    deals();
    money_row();
    snprintf(value(T("Class", "Klasse"), &g_deal_class, 0, 3, 1, MENU_CAR, g_deal_class == 3 ? T("Class 9, made for weapons: only for the death match, in place of a lent car", "Klasse 9, gebaut f\xfcr Waffen: nur f\xfcr das Death Match, statt eines Leihwagens")
             : T("Premium: most money to win. Bonsai: cheapest cars", "Premium: h\xf6" "chste Preisgelder. Bonsai: billigste Autos"))->shown, 64, "%s", g_deal_class == 3 ? T("Weapon cars", "Waffen-Autos") : class_name(g_deal_class));
    if (g_deal_class == 3 && career_weapon_car()) {      /* one at a time */
        const career_car *w = career_weapon_car();
        int at = car_index(w->car);
        info(T("Yours", "Deins"), at >= 0 ? g_cars[at].title : w->car);
        if (w->hired)
            go(T("Give it back", "Zur\xfc" "ckgeben"), DO_SELL_WEAPON_CAR, T("Costs nothing", "Kostet nichts"));
        else
            go(T("Sell it", "Verkaufen"), DO_SELL_WEAPON_CAR, T("Before another one can be bought or hired", "Bevor ein anderes gekauft oder gemietet werden kann"));
        if (!w->hired)
            snprintf(g_row[g_nrow - 1].shown, 64, "%s $", career_money(a, career_worth(w)));
        go(T("Back", "Zur\xfc" "ck"), GO_BACK, "");
        return;
    }
    if (g_ndeal) {
        car = g_cars[g_set.car].dir;
        const career_car *used = deal_used(g_dealer[g_deal]);
        snprintf(label, sizeof label, T("Car %d of %d", "Auto %d von %d"), g_deal + 1, g_ndeal);
        snprintf(value(label, &g_deal, 0, g_ndeal - 1, 1, MENU_CAR, T("The cheapest first, new and used", "Die billigsten zuerst, neu und gebraucht"))->shown, 64, "%.48s", g_cars[g_set.car].title);
        if (used) {                                      /* as it is: its paint, its kilometres, its damage */
            info(T("Used", "Gebraucht"), "");
            snprintf(g_row[g_nrow - 1].shown, 64, T("%.0f %s,  repairs %s $%s", "%.0f %s,  Reparatur %s $%s"), in_unit((float)used->km), unit_name(), career_money(a, career_repair_cost(used)), used->nitro ? T(",  nitro", ",  Nitro") : "");
        } else
            snprintf(value(T("Paint", "Lackierung"), &g_set.paint, 0, menu_paints(g_set.car) - 1, 1, MENU_CAR, T("The sponsors' colours", "Farben der Sponsoren"))->shown, 64, "%d / %d", g_set.paint + 1, menu_paints(g_set.car));
        info(T("Power, top speed", "Leistung, Spitze"), "");
        snprintf(g_row[g_nrow - 1].shown, 64, T("%d hp,  %.0f %s", "%d PS,  %.0f %s"), career_fact(car, "Leistung"), in_unit((float)career_fact(car, "TopSpeed")), g_set.mph ? "mph" : "km/h");
        info(T("Weight", "Gewicht"), "");
        snprintf(g_row[g_nrow - 1].shown, 64, "%d kg", career_fact(car, "AutoGewicht"));
        if (g_carinfo) {                                 /* cheat CARINFO (0x4beec2): the car's numbers, as the original's LOGWINDOW */
            career_car fresh;
            const career_car *c = used;
            if (!c) {
                memset(&fresh, 0, sizeof fresh), snprintf(fresh.car, sizeof fresh.car, "%s", car), c = &fresh;
            }
            info(T("New price, sale price", "Neupreis, Verkaufspreis"), "");
            char b[16];
            snprintf(g_row[g_nrow - 1].shown, 64, "%s $,  %s $", career_money(a, career_price(car)), career_money(b, career_worth(c)));
            info(T("Repairs, kilometres", "Reparatur, Kilometer"), "");
            snprintf(g_row[g_nrow - 1].shown, 64, "%s $,  %.0f %s", career_money(a, career_repair_cost(c)), in_unit((float)c->km), unit_name());
            info(T("Levels, nitro", "Stufen, Nitro"), "");
            snprintf(g_row[g_nrow - 1].shown, 64, "%d %d %d %d %d,  %s", c->part[0], c->part[1], c->part[2], c->part[3], c->part[4], c->nitro ? T("yes", "ja") : T("no", "nein"));
        }
        if (g_deal_class != 3)                           /* 0x52d559: the cars of class 9 are only hired (column Mietwagen, 0x48f290) */
            go(T("Buy", "Kaufen"), DO_BUY, deal_price(g_dealer[g_deal]) > g_car_game.money ? T("You cannot afford this one", "Das kannst du dir nicht leisten")
           : used ? T("It becomes your car for this class; the workshop can repair it", "Es wird dein Auto f\xfcr diese Klasse; die Werkstatt kann es reparieren") : T("It becomes your car for this class", "Es wird dein Auto f\xfcr diese Klasse"));
        if (g_deal_class != 3)
            snprintf(g_row[g_nrow - 1].shown, 64, "%s $", career_money(a, deal_price(g_dealer[g_deal])));
    }
    if (g_ndeal && !deal_used(g_dealer[g_deal]) && g_deal_class == 3) {
        go(T("Hire", "Mieten"), DO_HIRE, T("Costs nothing; the firm repairs it after each race; no tuning. Give it back any time", "Kostet nichts; die Firma repariert es nach jedem Rennen; kein Tuning. R\xfc" "ckgabe jederzeit"));
    }
    if (g_ndeal && !deal_used(g_dealer[g_deal])) {
        go(T("Test drive", "Probefahrt"), DO_TEST, T("Alone on a track chosen by lot, as long as you like", "Allein auf einer ausgelosten Strecke, so lange du willst"));
        snprintf(g_row[g_nrow - 1].shown, 64, "%s $", career_money(a, career_fee(car)));
    }
    go(T("Back", "Zur\xfc" "ck"), GO_BACK, "");
}

static void sponsor_rows(void)
{
    static career_sponsor s;
    char a[16], b[16], c[16];
    int may = career_may_sign();
    if (!may || g_offer >= career_sponsors())
        g_offer = g_car_game.sponsor < 0 ? 0 : g_car_game.sponsor;
    career_offer(g_offer, &s);
    if (may)
        snprintf(value(T("Company", "Firma"), &g_offer, 0, career_sponsors() - 1, 1, MENU_LIST, s.slogan)->shown, 64, "%s", s.name);
    else
        info(T("Company", "Firma"), s.name);
    info(T("Each season", "Jede Saison"), "");
    snprintf(g_row[g_nrow - 1].shown, 64, T("%s $  (%s)", "%s $  (%s)"), career_money(a, s.basic), class_name(g_class));
    info(T("Place 1, 2-3, 4-5", "Platz 1, 2-3, 4-5"), "");
    snprintf(g_row[g_nrow - 1].shown, 64, "%s / %s / %s $", career_money(a, s.win), career_money(b, s.second), career_money(c, s.fourth));
    info(T("Contract bonus", "Vertragspr\xe4mie"), "");
    snprintf(g_row[g_nrow - 1].shown, 64, "%s $", career_money(a, s.bonus));
    info(T("for that", "daf\xfcr n\xf6tig"), "");
    snprintf(g_row[g_nrow - 1].shown, 64, T("place %d in %d %% of the races, %d at the end", "Platz %d in %d %% der Rennen, am Ende Platz %d"), s.place, s.share, s.standing);
    if (may && g_offer != g_car_game.sponsor)
        go(T("Sign", "Unterschreiben"), DO_SIGN, T("You can change the sponsor only before the first races of a season", "Wechseln geht nur vor den ersten Rennen einer Saison"));
    else
        info(T("Contract", "Vertrag"), T("is running", "l\xe4uft"));
    go(T("Back", "Zur\xfc" "ck"), GO_BACK, "");
}

static void season_rows(void)
{
    static char label[8][40];
    const career_class *c = &g_car_game.c[g_class];
    int i, k;
    if (g_after_career && g_career_ended)                      /* the season is over: show where it leads */
        start(T("Go on", "Weiter"), SCREEN_LADDER, T("To the career ladder", "Zur Karriereleiter"), "");
    else if (g_after_career)
        start(T("Go on", "Weiter"), GO_DO + MENU_CAREER, T("To the next race", "Zum n\xe4" "chsten Rennen"), "");
    for (i = 0; g_after_career && i < g_career_nnews; i++)
        add(ROW_INFO, g_career_news[i], "")->does = 1;
    for (i = 1; i <= 8 && !(g_after_career && g_career_ended); i++)        /* after the last race the new season has begun */
        for (k = 0; k < 8; k++)
            if (career_standing(k) == i) {
                int at = car_index(c->rival[k]);
                snprintf(label[i - 1], sizeof label[i - 1], "%d.  %s", i, k ? c->name[k][0] && c->name[k][0] != '-' ? c->name[k] : T("Driver", "Fahrer") : T("You", "Du"));
                g_talk[g_nrow] = career_who(k);
                if (k && career_who(k) >= 0)
                    go(label[i - 1], DO_TALK, T("Eddi tells you about this driver", "Eddi erz\xe4hlt dir etwas \xfc" "ber diesen Fahrer"));
                else
                    info(label[i - 1], "");
                snprintf(g_row[g_nrow - 1].shown, 64, c->out[k] ? T("out, %d points   %.30s", "raus, %d Punkte   %.30s") : T("%d points   %.40s", "%d Punkte   %.40s"), c->points[k], k && at >= 0 ? g_cars[at].title : "");
                g_row[g_nrow - 1].does = !k && g_row[g_nrow - 1].kind == ROW_INFO;
            }
    g_ko = c->ko;
    if (!g_after_career && !c->next)
        snprintf(value(T("Mode", "Modus"), &g_ko, 0, 3, 1, MENU_LIST, g_ko & 2 ? ARMS_HELP : g_ko ? KO_HELP : T("All drivers stay to the end", "Alle fahren bis zum Schluss"))->shown, 64, "%s", mode_name(g_ko));
    else if (!g_after_career)
        info(T("Mode", "Modus"), mode_name(g_ko));
    if (!g_after_career)
        go(T("Back", "Zur\xfc" "ck"), GO_BACK, T("Points for places 1 to 6: 10, 6, 4, 3, 2, 1", "Punkte f\xfcr Platz 1 bis 6: 10, 6, 4, 3, 2, 1"));
}

static void stats_rows(void)                             /* own form of the original's SAISONSTATISTIK, SAISONVERLAUF and the player's record */
{
    static char text[8][64], label[34][48], shown[34][64];
    const career_game *g = &g_car_game;
    const career_class *c = &g->c[g_class];
    const int *t = g->tally;
    char a[24];
    int i, n = 0, k;
    snprintf(text[0], 64, "%d", t[TALLY_RACES]);
    info(T("Races", "Rennen"), text[0]);
    snprintf(text[1], 64, T("%d   (%d %%)", "%d   (%d %%)"), t[TALLY_WINS], t[TALLY_RACES] ? t[TALLY_WINS] * 100 / t[TALLY_RACES] : 0);
    info(T("Won", "Gewonnen"), text[1]);
    snprintf(text[2], 64, "%d", t[TALLY_PODIUM]);
    info(T("Places 1 to 3", "Platz 1 bis 3"), text[2]);
    snprintf(text[3], 64, "%d", t[TALLY_OUT]);
    info(T("Retired", "Ausgefallen"), text[3]);
    snprintf(text[4], 64, "%s $", career_money(a, t[TALLY_PRIZE]));
    info(T("Prize money", "Preisgeld"), text[4]);
    snprintf(text[5], 64, T("%d, titles: %d", "%d, davon %d Mal Meister"), t[TALLY_SEASONS], t[TALLY_TITLES]);
    info(T("Seasons ended", "Beendete Saisons"), text[5]);
    for (i = 0; i < 3; i++) {
        snprintf(label[n], 48, T("Best in %s", "Bestes in %s"), class_name(i));
        if (g->c[i].best)
            snprintf(shown[n], 64, T("place %d, %s league", "Platz %d, Liga %s"), g->c[i].best, league_name(g->c[i].best_league));
        else
            snprintf(shown[n], 64, "%s", T("no season ended yet", "noch keine Saison beendet"));
        info(label[n], shown[n]), n++;
    }
    go(T("Account", "Kontoauszug"), SCREEN_ACCOUNT, T("What came in and went out, the newest first", "Was hereinkam und hinausging, das Neueste zuerst"));
    snprintf(g_row[g_nrow - 1].shown, 64, "%s $", career_money(a, g->money));
    for (k = 0; k < 2; k++) {
        const career_race_done *r = k ? c->before : c->now;
        int m = k ? c->nbefore : c->nnow;
        if (!m)
            continue;
        snprintf(label[n], 48, "%s", k ? T("Season before", "Saison davor") : T("This season", "Diese Saison"));
        snprintf(shown[n], 64, "%s", class_name(g_class));
        info(label[n], shown[n]), n++;
        for (i = 0; i < m && n < 34; i++, n++) {
            snprintf(label[n], 48, "%d.  %.36s", i + 1, r[i].track);
            if (r[i].place < 0)
                snprintf(shown[n], 64, T("out (%d), standing %d, %d points", "raus (%d.), Tabelle %d., %d Pkt."), -r[i].place, r[i].standing, r[i].points);
            else
                snprintf(shown[n], 64, T("place %d, standing %d, %d points, %s $", "Platz %d, Tabelle %d., %d Pkt., %s $"), r[i].place, r[i].standing, r[i].points, career_money(a, r[i].prize));
            info(label[n], shown[n]);
        }
    }
    go(T("Back", "Zur\xfc" "ck"), GO_BACK, T("The season shown is of the class chosen in the career", "Die Saison ist die der Klasse, die in der Karriere gew\xe4hlt ist"));
}

static void account_rows(void)
{
    static char shown[64][64];
    static const char *const de[BOOKS] = {"Kauf", "Verkauf", "Probefahrt", "Transport", "Reparatur", "Tuning", "Nitro", "Waffen", "Waffe verkauft", "Preisgeld", "Sponsor",
                                          "Vertragspr\xe4mie", "Rennserie", "Sonderrennen", "Fuchsjagd"};
    static const char *const en[BOOKS] = {"Bought", "Sold", "Test drive", "Transport", "Repair", "Tuning", "Nitro", "Weapons", "Weapon sold", "Prize money", "Sponsor",
                                          "Contract bonus", "Race series", "Special race", "Fox hunt"};
    const career_game *g = &g_car_game;
    char a[24];
    int i, n = 0;
    go(T("Back", "Zur\xfc" "ck"), GO_BACK, T("The last 64 bookings are kept", "Die letzten 64 Buchungen bleiben"));
    if (!g->nbook)
        info(T("No bookings yet", "Noch keine Buchungen"), "");
    for (i = g->nbook - 1; i >= 0; i--, n++) {
        const career_booking *b = &g->book[i];
        snprintf(shown[n], 64, "%s%s $   %.36s", b->amount < 0 ? "- " : "+ ", career_money(a, b->amount < 0 ? -b->amount : b->amount), b->what[0] ? b->what : class_name(b->cls));
        info(g_set.german ? de[b->kind] : en[b->kind], shown[n]);
    }
}

static void ladder_rows(void)
{
    static char help[120];
    snprintf(help, sizeof help, T("Places 1 to 3 of a season go up and win the key: %d of 12 so far", "Platz 1 bis 3 einer Saison steigt auf und gewinnt den Schl\xfcssel: bisher %d von 12"), key_count());
    if (g_after_career)
        go(T("Go on", "Weiter"), GO_DO + MENU_CAREER, help);
    else
        go(T("Back", "Zur\xfc" "ck"), GO_BACK, help);
}

static int g_series_arms;
int menu_series(void)
{
    int track = g_set.track, weather = g_set.weather, random = g_set.random, reverse = g_set.reverse;
    menu_career();
    g_set.track = track, g_set.weather = weather, g_set.random = random, g_set.reverse = reverse;
    return g_series_arms;
}

static void series_rows(void)
{
    char a[16], b[16];
    double pot = (career_track(g_levels[g_set.track].level, g_set.reverse), career_pot(menu_laps(), 1));
    menu_series();
    if (!career_mine() || g_car_game.c[g_class].series) {
        go(T("Back", "Zur\xfc" "ck"), GO_BACK, "");
        return;
    }
    start(T("Start race", "Rennen starten"), GO_DO + MENU_SERIES, T("With your own car against the drivers of your championship", "Mit deinem Auto gegen die Fahrer deiner Meisterschaft"), "");
    snprintf(value(T("Track", "Strecke"), &g_set.track, 0, g_nlevels - 1, 1, MENU_TRACK, "")->shown, 64, "%s", g_levels[g_set.track].title);
    direction(&g_set.reverse, MENU_TRACK, 3, 1);
    weather();
    distance();
    onoff(T("Weapons", "Waffen"), &g_series_arms, 0, ARMS_HELP);
    if (g_series_arms)                                   /* the set that comes along */
        go(T("Your weapons", "Deine Waffen"), SCREEN_ARMS, T("The set for the races, and what you have", "Das Set f\xfcr die Rennen und was du hast"));
    info(T("Car", "Auto"), g_cars[g_set.car].title);
    info(T("Place 1, 2, 3", "Platz 1, 2, 3"), "");
    {
        char d[16];
        snprintf(g_row[g_nrow - 1].shown, 64, "%s / %s / %s $", career_money(a, (int)(pot * 8 / 36)), career_money(b, (int)(pot * 7 / 36)), career_money(d, (int)(pot * 6 / 36)));
    }
    info(T("Place 8", "Platz 8"), "");
    snprintf(g_row[g_nrow - 1].shown, 64, "%s $", career_money(a, (int)(pot / 36)));
    go(T("Back", "Zur\xfc" "ck"), GO_BACK, "");
}

static int g_role = 1;
int menu_hunter(void) { return g_role; }

static void hunt_rows(void)                              /* an offer of the career, driven with the own car */
{
    char name[40], a[16];
    int klass, pot;
    menu_career(), menu_special();
    if (!career_hunt() || !career_mine()) {
        go(T("Back", "Zur\xfc" "ck"), GO_BACK, "");
        return;
    }
    pot = career_special(name, sizeof name, &klass);
    start(T("Start the hunt", "Jagd starten"), GO_DO + MENU_SPECIAL, HUNT_HELP, "");
    snprintf(g_row[0].shown, 64, "%.40s, %s", g_levels[g_set.track].title, sky_name(g_set.weather));
    snprintf(value(T("You are", "Du bist"), &g_role, 1, 2, 1, 0, HUNT_HELP)->shown, 64, "%s", g_role == 1 ? T("the fox", "der Fuchs") : T("one of seven hunters", "einer von sieben J\xe4gern"));
    distance();
    info(T("Car", "Auto"), g_cars[g_set.car].title);
    info(T("If you win", "Bei Sieg"), "");
    snprintf(g_row[g_nrow - 1].shown, 64, "%s $", career_money(a, (int)(pot * 0.9 / (g_role == 1 ? 1 : 7) * menu_laps() / 3)));
    info(T("If you lose", "Bei Niederlage"), "");
    snprintf(g_row[g_nrow - 1].shown, 64, "%s $", career_money(a, (int)(pot * 0.1 / (g_role == 1 ? 1 : 7) * menu_laps() / 3)));
    info(T("Weapons", "Waffen"), career_hunt() > 1 ? T("from 15 s after the start, those you have", "ab 15 s nach dem Start, nur deine eigenen") : T("none", "keine"));
    go(T("Back", "Zur\xfc" "ck"), GO_BACK, T("The offer stays until the next one comes", "Das Angebot bleibt, bis das n\xe4" "chste kommt"));
}

static void career_do(int what)
{
    int at = g_car_game.use[g_class];
    if (what == DO_HIRE)
        career_hire(g_cars[g_set.car].dir, g_set.paint);
    else if (what == DO_BUY && g_ndeal && deal_used(g_dealer[g_deal]))
        career_buy_used(g_cars[g_set.car].dir, (g_dealer[g_deal] >> 10) - 1);
    else if (what == DO_BUY)
        career_buy(g_cars[g_set.car].dir, g_set.paint);
    else if (what == DO_SELL_WEAPON_CAR)
        career_sell(g_car_game.use[3]);
    else if (what >= DO_SLOT && what < DO_SLOT + 8)
        career_set_next(g_edit_set, what - DO_SLOT);
    else if (what >= DO_ITEM)
        career_arm(what - DO_ITEM);
    else if (what == DO_SIGN)
        career_sign(g_offer);
    else if (at >= 0)
        what == DO_REPAIR ? career_repair(at) : what == DO_NITRO ? career_nitro(at) : what == DO_SELL ? career_sell(at) : what == DO_PART + 8 ? career_set(at) : career_tune(at, what - DO_PART);
}

static void ghost_row(void)                              /* with the time to beat */
{
    static char was[80], shown[3][16];
    char now[80], level[24], a[24];
    row *r = value(T("Ghost", "Geist"), &g_set.ghost, 0, 2, 1, MENU_LIST, T("A recorded drive runs with you; your own is replaced when you are faster", "Eine Aufzeichnung f\xe4hrt mit; deine eigene wird ersetzt, wenn du schneller bist"));
    int k, ms;
    snprintf(level, sizeof level, "%s", g_levels[g_set.track].level);
    if (g_set.reverse & 1)
        level[0] = 'R';
    if (g_set.reverse & 2)
        strcat(level, "-m");
    snprintf(now, sizeof now, "%s %s %d %d", level, g_cars[g_set.car].dir, g_set.goal, g_set.triallaps);
    if (strcmp(now, was)) {                              /* looking into files in every frame would be too much */
        strcpy(was, now);
        for (k = 1; k < 3; k++)
            if ((ms = ghost_find(g_home, level, g_set.goal ? g_set.triallaps : 0, k == 1 ? g_cars[g_set.car].dir : NULL, NULL)) != 0)
                snprintf(shown[k], sizeof shown[k], "  (%s)", clock_text(a, ms / 1000.0f));
            else
                snprintf(shown[k], sizeof shown[k], "  (%s)", T("none yet", "noch keiner"));
    }
    if (g_fresh)
        *was = 0, g_fresh = 0;
    snprintf(r->shown, sizeof r->shown, "%s%s", !g_set.ghost ? T("off", "aus") : g_set.ghost == 1 ? T("with this car", "mit diesem Auto") : T("best of all cars", "bester aller Autos"), shown[g_set.ghost]);
}

static int in_arcade(void) { return g_depth > 0 && g_from[g_depth - 1] == SCREEN_ARCADE; }

/* ---- races between computers in the same network ---- */
static int picture(const char *path);
static char g_seat_text[RACE_CARS][40];
static menu_settings g_lent;                             /* client: the own settings while the host's count */

const char *menu_lan_name(void) { return g_arc.name[0] && !g_blank ? g_arc.name : T("Player", "Spieler"); }
static const char *side(const char *both, char *out, int size)    /* "english|german" */
{
    const char *cut = strchr(both, '|');
    snprintf(out, (size_t)size, "%.*s", (int)(g_set.german || !cut ? strlen(cut ? cut + 1 : both) : (size_t)(cut - both)), g_set.german && cut ? cut + 1 : both);
    return out;
}
static const char *lan_track(const char *dir, const char *level)
{
    int i;
    for (i = 0; i < g_nlevels; i++)
        if (!_stricmp(g_levels[i].dir, dir) && !_stricmp(g_levels[i].level, level))
            return g_levels[i].title;
    return NULL;
}
static int lan_car(const char *dir)
{
    int i;
    for (i = 0; i < g_ncars; i++)
        if (!_stricmp(g_cars[i].dir, dir))
            return i;
    return -1;
}

static char g_word[LAN_WORD + 1];                        /* never written to a file */
static int g_sure_seat = -1, g_sure_at;                  /* the player who is sent away with the next Enter */
const char *menu_lan_word(void) { return g_word; }
void menu_lan_set_word(const char *word) { snprintf(g_word, sizeof g_word, "%s", word); }
int menu_lan_seat(void) { return g_at < g_nrow && g_row[g_at].does > 1 ? g_row[g_at].does - 2 : -1; }

static void lan_screen(void)
{
    lan_game found[8];
    int i, n = lan_games(found, 8);
    static char label[8][40], text[96];
    go(T("Open a game", "Spiel er\xf6" "ffnen"), GO_DO + MENU_LANOPEN, T("The others in your network see it at once", "Die anderen in deinem Netzwerk sehen es sofort"));
    snprintf(add(ROW_TEXT, T("Your name", "Dein Name"), T("The others see this name", "Diesen Namen sehen die anderen"))->shown, 64, "%s%s", g_at != 1 ? menu_lan_name() : g_blank ? "" : g_arc.name, g_at == 1 ? "_" : "");
    snprintf(add(ROW_TEXT, T("Password", "Passwort"), T("Empty = open for everybody in the network", "Leer = offen f\xfcr alle im Netzwerk"))->shown, 64, "%s%s",
             g_word[0] || g_at == 2 ? g_word : T("none", "keines"), g_at == 2 ? "_" : ""), g_row[g_nrow - 1].does = 1;
    if (g_lan.bad)
        add(ROW_INFO, side(g_lan.bad, text, sizeof text), "")->does = 1;
    for (i = 0; i < n; i++) {
        const char *t = lan_track(found[i].dir, found[i].level);
        int fits = found[i].proto == LAN_PROTO && found[i].sim == LAN_VERSION, open = fits && (found[i].racing || found[i].players < RACE_CARS);
        if (!found[i].name[0] || !strcmp(found[i].name, "Player") || !strcmp(found[i].name, "Spieler"))      /* the host gave no name */
            snprintf(label[i], sizeof label[i], "%s", T("Network game", "Spiel im Netzwerk"));
        else
            snprintf(label[i], sizeof label[i], T("Game of %s", "Spiel von %s"), found[i].name);
        if (open)
            go(label[i], GO_DO + MENU_LANJOIN, found[i].racing ? T("Only for those who were in this race: back into it", "Nur f\xfcr die, die schon mitgefahren sind: zur\xfc" "ck ins Rennen") : T("Join this game", "Diesem Spiel beitreten"));
        else
            add(ROW_OFF, label[i], "");
        if (!fits)
            snprintf(g_row[g_nrow - 1].shown, 64, "%s", found[i].sim > LAN_VERSION || found[i].proto > LAN_PROTO ? T("newer version: please update", "neuere Version: bitte aktualisieren")
                     : T("older version: has to update", "\xe4ltere Version: muss aktualisieren"));
        else
            snprintf(g_row[g_nrow - 1].shown, 64, "%d / %d   %s%s", found[i].players, RACE_CARS, found[i].locked ? T("password, ", "Passwort, ") : "", found[i].racing ? T("race is on", "f\xe4hrt gerade") : t ? t : found[i].dir);
    }
    if (!n)
        info(g_lan.phase == LAN_JOINING ? T("Joining ...", "Trete bei ...") : T("Looking for games ...", "Suche Spiele ..."), "");
    go(T("Back", "Zur\xfc" "ck"), GO_BACK, "");
}

static int g_lan_kind, g_lan_fox, g_lan_races = 1, g_lan_fox_seat, g_lan_funny;       /* for this evening only; fox: place in the list of those who are here */
void menu_lan_rules(int *kind, int *fox, int *races) { *kind = g_lan_kind, *fox = g_lan_kind == 1 ? g_lan_fox_seat : 0, *races = g_lan_races; }
void menu_lan_set_rules(int kind, int races) { g_lan_kind = kind, g_lan_races = races; }
static const char *kind_name(int kind) { return kind == 1 ? T("fox hunting", "Fuchsjagd") : kind == 2 ? T("death match", "Death Match") : T("ordinary race", "normales Rennen"); }

static void rule_rows(void)                              /* host */
{
    int c, k = 0, seat[RACE_CARS + 1] = {0};
    snprintf(value(T("Kind of race", "Rennart"), &g_lan_kind, 0, 2, 1, 0, g_lan_kind == 2 ? DEATH_HELP : g_lan_kind ? HUNT_HELP : T("Everybody against everybody", "Jeder gegen jeden"))->shown, 64, "%s", kind_name(g_lan_kind));
    if (g_lan_kind == 1) {
        for (c = 0; c < RACE_CARS; c++)
            if (g_lan.seat[c].here)
                seat[++k] = c + 1;
        g_lan_fox = g_lan_fox > k ? 0 : g_lan_fox;
        snprintf(value(T("The fox", "Der Fuchs"), &g_lan_fox, 0, k, 1, 0, T("In turn: somebody else in each race", "Reihum: in jedem Rennen jemand anderes"))->shown, 64, "%s", g_lan_fox ? g_lan.seat[seat[g_lan_fox] - 1].name : T("in turn", "reihum"));
        g_lan_fox_seat = seat[g_lan_fox];
    }
    onoff(T("Funny Car allowed", "Funny Car erlaubt"), &g_lan_funny, 0, T("The car of the cheat MACHTHREE may be chosen", "Das Auto des Cheats MACHTHREE darf gewählt werden"));
    snprintf(value(T("Number of races", "Anzahl Rennen"), &g_lan_races, 1, 20, 1, 0, T("The points of all races are added up: 10, 6, 4, 3, 2, 1", "Die Punkte aller Rennen z\xe4hlen zusammen: 10, 6, 4, 3, 2, 1"))->shown, 64, g_lan_races > 1 ? "%d" : T("one, without points", "eines, ohne Punkte"), g_lan_races);
}

static void tally_rows(void)                            /* everybody: where the series stands */
{
    static char text[2][48];
    int c, best = -1, most = 0;
    if (!g_lan.done || g_lan.choice.races < 2)
        return;
    for (c = 0; c < RACE_CARS; c++)
        if (g_lan.seat[c].here && (best < 0 || g_lan.points[c] > most))
            best = c, most = g_lan.points[c];
    snprintf(text[0], sizeof text[0], g_lan.done < g_lan.choice.races ? T("After %d of %d races", "Nach %d von %d Rennen") : T("Final standing", "Endstand"), g_lan.done, g_lan.choice.races);
    add(ROW_INFO, text[0], "")->does = 1;
    snprintf(g_row[g_nrow - 1].shown, 64, g_lan.done < g_lan.choice.races ? T("%s leads with %d points", "%s f\xfchrt mit %d Punkten") : T("%s wins with %d points!", "%s gewinnt mit %d Punkten!"), best < 0 ? "" : g_lan.seat[best].name, most);
}

static void lobby_seats(void)
{
    int c, i, k;
    if (g_at != g_sure_at)
        g_sure_seat = -1;
    for (c = 0; c < RACE_CARS; c++) {
        const lan_seat *s = &g_lan.seat[c];
        char lacks[64] = "";
        row *r;
        if (!s->here)
            continue;
        for (i = 0; i < RACE_CARS && !lacks[0]; i++)     /* who does not have this car? */
            if (g_lan.seat[i].here && g_lan.seat[i].missing & 2 << c)
                snprintf(lacks, sizeof lacks, T("%.15s lacks this car", "fehlt bei %.15s"), g_lan.seat[i].name);
        k = lan_car(s->car);
        if (g_lan.done && g_lan.choice.races > 1)
            snprintf(g_seat_text[c], sizeof g_seat_text[c], "%s: %d", s->name, g_lan.points[c]);
        else
            snprintf(g_seat_text[c], sizeof g_seat_text[c], "%d. %s", c + 1, s->name);
        if (g_lan.host && g_lan.phase == LAN_LOBBY && c != g_lan.me)
            go(g_seat_text[c], GO_DO + MENU_REMOVE, g_sure_seat == c ? T("Once more: this computer cannot come back into this game", "Noch einmal: dieser Computer kann nicht mehr in dieses Spiel zur\xfc" "ck") : T("Enter: remove the player", "Enter: Spieler entfernen")),
                r = &g_row[g_nrow - 1], r->does = c + 2;
        else
            r = add(ROW_INFO, g_seat_text[c], ""), r->does = c == g_lan.me;
        snprintf(r->shown, 64, "%.30s   %s", k < 0 ? s->car : g_cars[k].title, g_lan.host && g_sure_seat == c ? T("remove?", "entfernen?") : lacks[0] ? lacks : s->silent > 2 ? T("no connection", "keine Verbindung") : c == g_lan.boss ? T("host", "Veranstalter")
                 : s->ready ? T("ready", "bereit") : T("not ready", "nicht bereit"));
    }
}

static void lobby(void)
{
    static char text[2][96], warn[96];
    int c, n = 0, ready = 1, lack = -1;
    for (c = 0; c < RACE_CARS; c++)
        if (g_lan.seat[c].here) {
            n++, ready &= c == g_lan.boss || g_lan.seat[c].ready;
            lack = g_lan.seat[c].missing ? c : lack;
        }
    if (g_lan.bad && g_lan.who[0])
        snprintf(warn, sizeof warn, "%s %s", g_lan.who, side(g_lan.bad, text[0], sizeof text[0]));
    if (g_lan.phase == LAN_LOADING || g_lan.phase == LAN_RACING) {
        info(g_lan.phase == LAN_LOADING ? T("Loading the race ...", "Das Rennen wird geladen ...") : T("The others are still racing ...", "Die anderen fahren noch ..."), "");
        lobby_seats();
        go(T("Leave the game", "Spiel verlassen"), GO_DO + MENU_LANLEAVE, "");
        return;
    }
    if (g_lan.host) {
        if (n > 1 && ready && lack < 0)
            start(T("Start race", "Rennen starten"), GO_DO + MENU_LANRACE, T("For everybody in the lobby", "F\xfcr alle in der Lobby"), "");
        else {
            snprintf(text[1], sizeof text[1], "%s", n < 2 ? T("Waiting for players ...", "Warte auf Mitspieler ...") : lack >= 0 ? T("A car or the track is missing", "Ein Auto oder die Strecke fehlt") : T("Not all are ready", "Noch nicht alle bereit"));
            add(ROW_INFO, text[1], "")->does = 1;
        }
        if (g_lan.bad && g_lan.who[0])
            add(ROW_INFO, warn, "")->does = 1;
        tally_rows();
        car_rows();
        for (c = 0; c < RACE_CARS; c++)
            if (g_lan.seat[c].here && g_lan.seat[c].missing & 1)
                add(ROW_INFO, T("This track is missing at", "Diese Strecke fehlt bei"), "")->does = 1, snprintf(g_row[g_nrow - 1].shown, 64, "%s", g_lan.seat[c].name);
        weather();
        rule_rows();
        if (g_lan_kind != 2)
            distance();
        if (g_set.opponents > RACE_CARS - n)
            g_set.opponents = RACE_CARS - n;
        value(T("Computer drivers", "Computergegner"), &g_set.opponents, 0, RACE_CARS - n, 1, 0, T("They take the free places", "Sie nehmen die freien Pl\xe4tze"));
        go(T("Race options", "Rennoptionen"), SCREEN_OPTIONS, T("Opponents, damage, weapons, nitro, driving physics", "Gegner, Schaden, Waffen, Nitro, Fahrphysik"));
    } else {
        if (g_lan.choice.items == 2 && g_lan.choice.kind != 2)
            go(T("Choose the weapons", "Waffen w\xe4hlen"), SCREEN_PICK, T("The host lets everybody pick eight", "Der Host l\xe4sst jeden acht w\xe4hlen"));
        const char *t = lan_track(g_lan.choice.dir, g_lan.choice.level);
        start(g_lan.seat[g_lan.me].ready ? T("Ready: waiting for the host", "Bereit: warte auf den Start") : T("I am ready", "Ich bin bereit"), GO_DO + MENU_READY, T("The host starts when all are ready", "Der Veranstalter startet, wenn alle bereit sind"), "");
        if (g_ncars) {
            const menu_car *k = &g_cars[g_set.car];
            snprintf(value(T("Car", "Auto"), &g_set.car, 0, g_ncars - 1, 1, MENU_CAR, T("All cars of the game", "Alle Autos des Spiels"))->shown, 64, k->old_paints ? "%.30s  (%.30s)" : "%s", k->title, k->old_title);
            snprintf(value(T("Paint", "Lackierung"), &g_set.paint, 0, menu_paints(g_set.car) - 1, 1, MENU_CAR, T("The sponsors' colours", "Farben der Sponsoren"))->shown, 64, "%d / %d", g_set.paint + 1, menu_paints(g_set.car));
        }
        info(T("Track", "Strecke"), t ? t : T("you do not have it", "fehlt bei dir"));
        snprintf(text[1], sizeof text[1], g_lan.choice.laps == 1 ? T("%d lap, %d computer drivers%s%s", "%d Runde, %d Computergegner%s%s") : T("%d laps, %d computer drivers%s%s", "%d Runden, %d Computergegner%s%s"), g_lan.choice.laps, g_lan.choice.opponents,
                 g_lan.choice.items ? T(", weapons", ", Waffen") : "", g_lan.choice.nitro ? ", Nitro" : "");
        info(T("Conditions", "Bedingungen"), sky_name(g_lan.choice.weather));
        snprintf(text[0], sizeof text[0], g_lan.choice.races > 1 ? T("%s, %d races", "%s, %d Rennen") : "%s", kind_name(g_lan.choice.kind), g_lan.choice.races);
        if (g_lan.choice.kind == 1)
            snprintf(text[0] + strlen(text[0]), sizeof text[0] - strlen(text[0]), T("; fox: %s", "; Fuchs: %s"), g_lan.choice.fox ? g_lan.seat[g_lan.choice.fox - 1].name : T("in turn", "reihum"));
        info(T("Kind of race", "Rennart"), text[0]);
        tally_rows();
        info(T("Race", "Rennen"), text[1]);
    }
    lobby_seats();
    go(g_lan.host ? T("Close the game", "Spiel beenden") : T("Leave the game", "Spiel verlassen"), GO_DO + MENU_LANLEAVE, "");
}

int menu_lan_game(void)
{
    int i, n = 0;
    for (i = 0; i < g_at; i++)
        n += g_row[i].go == GO_DO + MENU_LANJOIN || (g_row[i].kind == ROW_OFF && g_screen == SCREEN_LAN);
    return n;
}

void menu_lan_step(void)
{
    lan_seat *s = &g_lan.seat[g_lan.me];
    int c, miss = 0;
    static int was;
    if (g_lan.phase == LAN_LOADING || g_lan.phase == LAN_RACING)
        return;                                          /* what was agreed stays */
    if (g_ncars && cheat_is_car(g_cars[g_set.car].dir) && !g_lan.choice.funny && !(g_lan.host && g_lan_funny))
        g_set.car = (g_set.car + (g_set.car == (was + g_ncars - 1) % g_ncars ? g_ncars - 1 : 1)) % g_ncars, g_set.paint = 0;     /* passed over, the way it was going */
    was = g_set.car;
    if (g_ncars)
        snprintf(s->car, sizeof s->car, "%s", g_cars[g_set.car].dir), s->paint = menu_paint(g_set.car, g_set.paint);
    snprintf(s->name, sizeof s->name, "%.15s", menu_lan_name());
    s->gears = g_set.manual, s->pedals = !g_set.brakeback;
    memcpy(s->arms, g_set.arms, sizeof s->arms);
    if (g_lan.host) {
        lan_choice *o = &g_lan.choice;
        snprintf(o->dir, sizeof o->dir, "%s", g_levels[g_set.track].dir), snprintf(o->level, sizeof o->level, "%s", g_levels[g_set.track].level);
        o->reverse = g_set.reverse, o->weather = g_set.weather, o->laps = menu_laps(), o->opponents = g_set.opponents, o->strength = g_set.strength;
        o->items = g_set.items, o->damage = g_set.damage, o->nitro = g_set.nitro, o->trees = g_set.trees, o->wait = g_set.wait, o->gravity = g_set.gravity, o->grip = g_set.grip, o->field = g_set.field;
        menu_lan_rules(&o->kind, &o->fox, &o->races);
        o->funny = g_lan_funny;
        if (o->kind == 2)
            o->items = 1;
    }
    if (g_lan.choice.dir[0] && !lan_track(g_lan.choice.dir, g_lan.choice.level))
        miss = 1;
    for (c = 0; c < RACE_CARS; c++)
        miss |= g_lan.seat[c].here && g_lan.seat[c].car[0] && lan_car(g_lan.seat[c].car) < 0 ? 2 << c : 0;
    s->missing = miss;
}

int menu_lan_borrow(void)
{
    const lan_choice *o = &g_lan.choice;
    int i, was = g_set.track, back = g_set.reverse;
    if (!g_lent_on)
        g_lent = g_set, g_lent_on = 1;
    for (i = 0; i < g_nlevels; i++)
        if (!_stricmp(g_levels[i].dir, o->dir) && !_stricmp(g_levels[i].level, o->level))
            g_set.track = i;
    g_set.reverse = o->reverse, g_set.weather = o->weather, g_set.laps = o->laps, g_set.opponents = o->opponents, g_set.strength = o->strength;
    g_set.items = o->items, g_set.damage = o->damage, g_set.nitro = o->nitro, g_set.trees = o->trees, g_set.wait = o->wait, g_set.gravity = o->gravity, g_set.grip = o->grip;
    g_lan_kind = o->kind, g_lan_fox = 0, g_lan_fox_seat = o->fox, g_lan_races = max(o->races, 1), g_lan_funny = o->funny;        /* should this computer become the host */
    g_set.field = o->field, g_set.bykm = g_set.random = g_set.hunt = 0;
    return g_set.track != was || (g_set.reverse ^ back) & 2;
}

void menu_lan_return(void)
{
    const menu_settings *o = &g_lent;
    if (!g_lent_on)
        return;
    g_set.track = o->track, g_set.reverse = o->reverse, g_set.weather = o->weather, g_set.laps = o->laps, g_set.opponents = o->opponents, g_set.strength = o->strength;
    g_set.items = o->items, g_set.damage = o->damage, g_set.nitro = o->nitro, g_set.trees = o->trees, g_set.wait = o->wait, g_set.gravity = o->gravity, g_set.grip = o->grip;
    g_set.field = o->field, g_set.bykm = o->bykm, g_set.random = o->random, g_set.hunt = o->hunt;
    g_lent_on = 0;
}

static int g_film_group;
static void film_rows(void)                              /* all clips of the game, also those that nothing calls */
{
    const film_info *f;
    int i, n = film_list(&f), left = 0, most = n && f[n - 1].group >= FILM_GROUPS - 3 ? FILM_GROUPS - 1 : FILM_GROUPS - 4;       /* N.I.C.E. 1 there? */
    g_film_group = g_film_group > most ? most : g_film_group;
    snprintf(value(T("Eddi speaks up", "Eddi meldet sich"), &g_set.eddi, 0, 2, 1, MENU_LIST, T("Clips that come by themselves; any key ends them", "Filme, die von selbst kommen; jede Taste beendet sie"))->shown, 64, "%s",
             g_set.eddi > 1 ? T("everywhere", "\xfc" "berall") : g_set.eddi ? T("in the career", "in der Karriere") : T("never", "nie"));
    go(T("A tip from Eddi", "Ein Tipp von Eddi"), DO_TIP, g_film_tip[0] ? g_film_tip : T("What one should know", "Was man wissen sollte"));
    snprintf(value(T("Clips", "Filme"), &g_film_group, 0, most, 1, MENU_LIST, "")->shown, 64, "%s", film_group(g_film_group));
    for (i = 0; i < n; i++)
        if (f[i].group == g_film_group && left < 200)
            go(f[i].title, DO_FILM, strlen(f[i].text) > 52 ? f[i].text : ""), g_row[g_nrow - 1].min = i, left++;
    if (!n)
        add(ROW_OFF, T("The folders with the clips are missing", "Die Ordner mit den Filmen fehlen"), "");
    go(T("Back", "Zur\xfc" "ck"), GO_BACK, "");
}

static int g_catch, g_catch_what;                        /* waiting for a key (1) or a gamepad input (2) for this action */
static char g_catch_help[160];
static void build(void);
void menu_pads(void) { if (g_screen == SCREEN_KEYS) build(); }
static void noise(const char *name);
static void bind_rows(int pad)
{
    int i;
    for (i = 0; i < CTLS; i++) {
        row *r;
        go(bind_action(i, g_set.german), DO_BIND, g_catch_help[0] ? g_catch_help
           : pad ? T("The new one comes first, the old one stays as the second", "Das neue gilt zuerst, das alte bleibt als zweites")
                 : T("The new key comes first, the old one stays as the second", "Die neue Taste gilt zuerst, die alte bleibt als zweite"));
        r = &g_row[g_nrow - 1], r->min = i;
        snprintf(r->shown, sizeof r->shown, "%s", g_catch && g_catch_what == i ? (pad ? T("press ...   Start: cancel", "dr\xfc" "cken ...   Start: abbrechen") : T("press a key ...   Esc: cancel", "Taste dr\xfc" "cken ...   Esc: abbrechen"))
                 : bind_text(pad, i, g_set.german));
    }
    go(T("As at the start", "Wie am Anfang"), DO_BIND_DEFAULT, pad ? T("All buttons and sticks as they were first", "Alle Kn\xf6pfe und Sticks wie zu Beginn") : T("All keys as they were first", "Alle Tasten wie zu Beginn"));
    go(T("Back", "Zur\xfc" "ck"), GO_BACK, "");
}

static void n1_rows(void)                                /* the folder of N.I.C.E. 1: its tracks (and cars) */
{
    static char about[160];
    int n, i;
    char d[24], l[24], t[64];
    for (n = i = 0; i < N1_LEVELS; i++)
        n += n1_level(i, d, l, t);
    if (n1_dir()[0])
        snprintf(about, sizeof about, T("%s: %d tracks", "%s: %d Strecken"), n1_dir(), n);
    else
        snprintf(about, sizeof about, "%s", T("Not found; choose its folder (\"Have a N.I.C.E. day!\")", "Nicht gefunden; w\xe4hle den Ordner (\"Have a N.I.C.E. day!\")"));
    go(T("N.I.C.E. 1 folder", "N.I.C.E.-1-Ordner"), GO_DO + MENU_N1DIR, about);
    {
        const char *name = n1_dir(), *s;
        for (s = name; *s; s++)
            if ((*s == '\\' || *s == '/') && s[1])
                name = s + 1;
        snprintf(g_row[g_nrow - 1].shown, 64, "%s", n1_dir()[0] ? name : T("none", "keiner"));
    }
    if (n1_chosen())
        go(T("Find N.I.C.E. 1 by itself", "N.I.C.E. 1 selbst suchen"), GO_DO + MENU_N1GOG, T("Back to the installation of GOG.com (the one installed last), else of Steam", "Zur\xfc" "ck zur Installation von GOG.com (die zuletzt installierte), sonst von Steam"));
}

static int g_title_on[96];                               /* the switches of the music screen, written back in change() */
static void music_rows(void)
{
    static char label[96][72];
    const music_title *t;
    int n = music_titles(&t), i, any = 0;
    for (i = 0; i < n && i < 96; i++) {
        if (t[i].source == MUSIC_OWN)
            continue;
        snprintf(label[i], sizeof label[i], "N.I.C.E. %d:  %.48s", t[i].source == MUSIC_N1 ? 1 : 2, t[i].name);
        g_title_on[i] = music_on(&t[i]), any = 1;
        onoff(label[i], &g_title_on[i], 0, music_where(t[i].source));
    }
    if (!music_where(MUSIC_N2)[0])
        info("N.I.C.E. 2", T("no soundtrack found", "kein Soundtrack gefunden"));
    if (!music_where(MUSIC_N1)[0])
        info("N.I.C.E. 1", T("no soundtrack found", "kein Soundtrack gefunden"));
    go(T("Own folder", "Eigener Ordner"), GO_DO + MENU_MUSICDIR, T("WAV, MP3, WMA, M4A or FLAC", "WAV, MP3, WMA, M4A oder FLAC"));
    snprintf(g_row[g_nrow - 1].shown, 64, "%s", g_music_dir[0] ? (strrchr(g_music_dir, '\\') ? strrchr(g_music_dir, '\\') + 1 : g_music_dir) : T("none", "keiner"));
    if (g_music_dir[0]) {
        static char count[48];
        for (i = 0, any = 0; i < n; i++)
            any += t[i].source == MUSIC_OWN;
        snprintf(count, sizeof count, T("%d titles in %s", "%d Titel in %s"), any, g_music_dir);
        onoff(T("Own music", "Eigene Musik"), &g_set.ownmusic, 0, count);
    }
    go(T("Back", "Zur\xfc" "ck"), GO_BACK, T("Changes count from the next race on", "\xc4nderungen gelten ab dem n\xe4" "chsten Rennen"));
}

int menu_catching(void) { return g_catch; }

void menu_caught(int code)
{
    int dev = g_catch - 1, lost;
    if (!g_catch)
        return;
    g_catch_help[0] = 0;
    if (code && !bind_allowed(dev, code)) {
        snprintf(g_catch_help, sizeof g_catch_help, T("%s is kept for something else; try another one", "%s ist schon fest vergeben; bitte eine andere"), bind_input(dev, code, g_set.german));
        build();
        return;
    }
    g_catch = 0;
    if (code) {
        lost = bind_set(dev, g_catch_what, code);
        if (lost >= 0)
            snprintf(g_catch_help, sizeof g_catch_help, T("%s no longer does: %s", "%s gilt nicht mehr f\xfcr: %s"), bind_input(dev, code, g_set.german), bind_action(lost, g_set.german));
        noise("Klick");
        settings_save();
    } else
        noise("Cancel");
    build();
}

/* what the program has found: both games, demo, music, add-on; where to get what is missing */
static const char *g_open_row[24];                       /* folder or address that Enter opens on this row */
static void shown(const char *s) { snprintf(g_row[g_nrow - 1].shown, 64, "%s", s); }
static void opens(const char *label, const char *state, const char *what, const char *help)
{
    go(label, GO_DO + MENU_OPEN, help);
    shown(state);
    if (g_nrow <= 24)
        g_open_row[g_nrow - 1] = what;
}
const char *menu_open_what(void) { return g_screen == SCREEN_CONTENT && g_at < 24 && g_open_row[g_at] ? g_open_row[g_at] : ""; }

static void content_rows(void)
{
    static char n2[64], n1[64], music[2][64], own[64], path[300], help[2][300];
    static const char *const shop[2] = {"https://store.steampowered.com/app/1286440/", "https://store.steampowered.com/app/1285980/"};
    const menu_car *k;
    const music_title *t;
    int i, tracks = 0, cars = 0, first = 0, pack = 0, count[MUSIC_SOURCES] = {0}, n = music_titles(&t);
    int there = n1_is_folder(n1_dir());                   /* also when the folder that was set is gone */
    char d[24], l[24], name[64];
    memset((void *)g_open_row, 0, sizeof g_open_row);
    for (i = 0; i < g_nlevels; i++)
        tracks += strncmp(g_levels[i].dir, "N1", 2) != 0;
    for (i = 0, k = g_cars; i < g_ncars; i++)
        cars += strncmp(k[i].dir, "N1", 2) != 0;
    for (i = 0; i < N1_LEVELS; i++)
        *(i < 12 ? &first : &pack) += n1_level(i, d, l, name);
    for (i = 0; i < n; i++)
        count[t[i].source]++;
    snprintf(path, sizeof path, "%s\\BreakNeck.exe", g_game_dir);
    snprintf(n2, sizeof n2, T("%s 1.0.4:  %d tracks, %d cars", "%s 1.0.4:  %d Strecken, %d Autos"),
             strstr(g_game_dir, "\\steamapps\\") ? "Steam" : GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES ? T("English", "englisch") : T("German", "deutsch"), tracks, cars);
    snprintf(help[0], sizeof help[0], T("Open the folder %s", "Ordner %s \xf6" "ffnen"), g_game_dir);
    snprintf(help[1], sizeof help[1], T("%s; choose another folder", "%s; anderen Ordner w\xe4hlen"), n1_dir());
    opens("N.I.C.E. 2", n2, g_game_dir, help[0]);
    if (!career_possible())
        add(ROW_OFF, T("Career data", "Karriere-Daten"), T("The file nice_2.dat of the original is missing: no career", "Die Datei nice_2.dat des Originals fehlt: keine Karriere")), shown(T("not found", "nicht gefunden"));
    go("N.I.C.E. 1", GO_DO + MENU_N1DIR, there ? help[1] : T("Choose its folder; brings more tracks, three cars and ball bearings", "W\xe4hle den Ordner; bringt weitere Strecken, drei Autos und Kugellager"));
    snprintf(n1, sizeof n1, T("%d tracks", "%d Strecken"), first);
    shown(there ? n1 : T("not found", "nicht gefunden"));
    if (there) {
        snprintf(name, sizeof name, T("%d tracks", "%d Strecken"), pack);
        add(ROW_INFO, "N.I.C.E. 1 Track Pack", ""), shown(pack ? name : T("only in the German version", "nur in der deutschen Fassung"));
    } else
        opens(T("Get N.I.C.E. 1", "N.I.C.E. 1 holen"), "GOG.com", "https://www.gog.com/en/game/have_a_nice_day", T("Shop page in the browser; the German version has 13 more tracks", "Shopseite im Browser; die deutsche Fassung hat 13 Strecken mehr"));
    go(T("Demo cars of 1998", "Demo-Autos 1998"), GO_DO + MENU_IMPORT, n2d_extra()[0] ? T("Two more cars, and the original names and looks of 19 others; load them again", "Zwei weitere Autos, dazu Originalnamen und Aussehen von 19 anderen; neu einlesen") : T("Two more cars, and the original names and looks of 19 others; choose the ISO or ZIP", "Zwei weitere Autos, dazu Originalnamen und Aussehen von 19 anderen; ISO oder ZIP w\xe4hlen"));
    shown(n2d_extra()[0] ? T("loaded", "geladen") : T("not found", "nicht gefunden"));
    if (!n2d_extra()[0])
        opens(T("Get the demo", "Demo holen"), "archive.org", "https://archive.org/details/nice-2-demo", T("Free download in the browser (ISO, 24 MB)", "Gratis-Download im Browser (ISO, 24 MB)"));
    for (i = 0; i < 2; i++) {
        int s = i ? MUSIC_N1 : MUSIC_N2;
        snprintf(music[i], sizeof music[i], T("%d titles", "%d Titel"), count[s]);
        opens(i ? T("Music of N.I.C.E. 1", "Musik von N.I.C.E. 1") : T("Music of N.I.C.E. 2", "Musik von N.I.C.E. 2"), count[s] ? music[i] : T("not found", "nicht gefunden"), count[s] ? music_where(s) : shop[i],
              count[s] ? music_where(s) : i ? T("Free on Steam, but needs N.I.C.E. 1 there", "Gratis auf Steam, braucht dort aber N.I.C.E. 1") : T("Free on Steam, but needs N.I.C.E. 2 there", "Gratis auf Steam, braucht dort aber N.I.C.E. 2"));
    }
    go(T("Own music", "Eigene Musik"), GO_DO + MENU_MUSICDIR, T("Choose a folder with WAV, MP3, WMA, M4A or FLAC", "W\xe4hle einen Ordner mit WAV, MP3, WMA, M4A oder FLAC"));
    snprintf(own, sizeof own, T("%d titles", "%d Titel"), count[MUSIC_OWN]);
    shown(g_music_dir[0] ? own : T("no folder chosen", "kein Ordner gew\xe4hlt"));
    if (hd_tool_there())
        add(ROW_INFO, T("HD add-on", "HD-Zusatz"), ""), shown(g_set.hdtex ? T("installed, switched on", "installiert, eingeschaltet") : T("installed, switched off", "installiert, ausgeschaltet"));
    else
        opens(T("HD add-on", "HD-Zusatz"), T("not found", "nicht gefunden"), N2_WEB "/releases", T("Download page in the browser", "Download-Seite im Browser"));
    if (!audio_media())
        add(ROW_OFF, "Media Foundation", T("Missing on N editions of Windows: then music plays only from WAV files", "Fehlt auf den N-Ausgaben von Windows: Musik dann nur aus WAV-Dateien")), shown(T("not found", "nicht gefunden"));
    go(T("Back", "Zur\xfc" "ck"), GO_BACK, "");
}

static void build(void)
{
    int i;
    g_nrow = g_pin = 0;
    switch (g_screen) {
    case SCREEN_MAIN:
        go(T("Quick race", "Einzelrennen"), SCREEN_RACE, T("Choose track, car and conditions", "Strecke, Auto und Bedingungen w\xe4hlen"));
        go(T("Training and time attack", "Training und Zeitfahren"), SCREEN_TRIAL, T("Alone on the track, against the clock and your ghost", "Allein auf der Strecke, gegen die Uhr und deinen Geist"));
        if (career_possible())
            go(T("Career", "Karriere"), g_car_game.on ? SCREEN_CAREER : SCREEN_CARNEW, g_car_game.on ? T("Go on with the running career", "Die laufende Karriere fortsetzen") : T("Buy cars, tune them, rise from league to league", "Autos kaufen, tunen und von Liga zu Liga aufsteigen"));
        else
            add(ROW_OFF, T("Career", "Karriere"), T("The file nice_2.dat of the original is missing", "Die Datei nice_2.dat des Originals fehlt"));
        go(T("Arcade game", "Arcade-Spiel"), g_arc.on ? SCREEN_ARCADE : SCREEN_SIGN, g_arc.on ? T("Go on with the running game", "Das laufende Spiel fortsetzen") : T("Four levels, points, new cars for good places", "Vier Level, Punkte, neue Autos f\xfcr gute Pl\xe4tze"));
        go(T("Multiplayer (LAN)", "Mehrspieler (LAN)"), GO_DO + MENU_LAN, T("Races with other computers in the same network", "Rennen mit anderen Computern im selben Netzwerk"));
        go(T("Best laps", "Bestzeiten"), SCREEN_RECORDS, T("The fastest lap of each car on every track", "Die schnellste Runde jedes Autos auf jeder Strecke"));
        go("Hall of Fame", SCREEN_FAME, T("The best arcade games", "Die besten Arcade-Spiele"));
        go("Replays", SCREEN_REPLAYS, T("Watch recorded races", "Aufgezeichnete Rennen ansehen"));
        go(T("Settings", "Einstellungen"), SCREEN_SETTINGS, T("Picture, sound and language", "Bild, Ton und Sprache"));
        go(T("Found content", "Gefundene Inhalte"), SCREEN_CONTENT, T("What was found on this computer, and where to get the rest", "Was auf diesem Computer gefunden wurde, und woher du den Rest bekommst"));
        go(T("Quit", "Beenden"), SCREEN_QUIT, T("Back to Windows", "Zur\xfc" "ck zu Windows"));
        break;
    case SCREEN_LAN: lan_screen(); break;
    case SCREEN_LOBBY: lobby(); break;
    case SCREEN_RACE:
        start(T("Start race", "Rennen starten"), GO_DO + MENU_RACE, "", "");
        snprintf(value(T("Kind of race", "Rennart"), &g_set.hunt, 0, 3, 1, MENU_LIST, g_set.hunt == 3 ? DEATH_HELP : !g_set.hunt ? T("Everybody against everybody", "Jeder gegen jeden") : HUNT_HELP)->shown, 64, "%s",
                 !g_set.hunt ? T("ordinary race", "normales Rennen") : g_set.hunt == 1 ? T("fox hunting: you are the fox", "Fuchsjagd: du bist der Fuchs") : g_set.hunt == 3 ? T("death match", "Death Match") : T("fox hunting: you hunt", "Fuchsjagd: du jagst"));
        car_rows();
        weather();
        if (g_set.hunt != 3)
            distance();
        value(T("Opponents", "Gegner"), &g_set.opponents, g_set.hunt ? 1 : 0, 7, 1, 0,
              !g_set.hunt ? T("You start from the last place", "Du startest vom letzten Platz")
              : g_set.hunt == 3 ? ""
              : g_set.hunt == 1 ? T("The fox starts from the first place", "Der Fuchs startet vom ersten Platz") : T("You start right behind the fox", "Du startest direkt hinter dem Fuchs"));
        if (g_set.hunt && !g_set.opponents)
            snprintf(g_row[g_nrow - 1].shown, 64, "1");
        go(T("Race options", "Rennoptionen"), SCREEN_OPTIONS, T("Opponents, damage, weapons, nitro, driving physics", "Gegner, Schaden, Waffen, Nitro, Fahrphysik"));
        go(T("Track tour", "Streckenfahrt"), GO_DO + MENU_RIDE, T("A camera ride along the whole track", "Kamerafahrt \xfc" "ber die ganze Strecke"));
        go(T("Back", "Zur\xfc" "ck"), GO_BACK, "");
        break;
    case SCREEN_OPTIONS:
        if (!in_arcade())                                /* there both follow from your car */
            snprintf(value(T("Opponents' cars", "Autos der Gegner"), &g_set.field, 0, 2, 1, MENU_LIST, "")->shown, 64, "%s",
                 g_set.field == 2 ? T("the same as yours", "dasselbe wie deins") : g_set.field ? T("all classes", "alle Klassen") : T("your class", "deine Klasse"));
        strcat(value(T("Strength", "Gegnerst\xe4rke"), &g_set.strength, 20, 120, 5, 0, T("How fast the opponents drive", "Wie schnell die Gegner fahren"))->shown, " %");
        onoff(T("Adapt strength", "St\xe4rke anpassen"), &g_set.adapt, 0, T("They follow your results, between 50 and 100 %", "Sie richtet sich nach deinen Ergebnissen, zwischen 50 und 100 %"));
        if (g_show_strength && g_car_game.on) {          /* cheat MCCOY (0x51af7d): the sliders of the classes' strengths, shown */
            info(T("Career: Premium, Classic, Bonsai, others", "Karriere: Premium, Classic, Bonsai, andere"), "");
            snprintf(g_row[g_nrow - 1].shown, 64, "%d %d %d %d %%", g_car_game.str[0], g_car_game.str[1], g_car_game.str[2], g_car_game.str[3]);
        }
        onoff(T("Paid repairs", "Reparatur bezahlt"), &g_set.paid_repair, 0, T("On: only if you can pay. Off: always, if need be on credit, as in the original", "An: nur wenn du zahlen kannst. Aus: immer, notfalls auf Kredit, wie im Original"));
        onoff(T("Adapt in the career", "Anpassen in der Karriere"), &g_set.career_adapt, 0, T("Opponents get faster after good races and slower after bad ones", "Gegner werden nach guten Rennen schneller, nach schlechten langsamer"));
        if (g_lan.phase != LAN_LOBBY)                    /* as the original since 1.0.2: the rule knows one player only (0x427520) */
            onoff(T("Opponents wait", "Gegner warten"), &g_set.wait, 0, T("They slow down when you are last and far behind", "Sie fahren langsamer, wenn du weit abgeschlagen Letzter bist"));
        if (g_lan.phase != LAN_LOBBY)
            onoff("Warm-up", &g_set.warmup, 0, T("Laps alone before the race, with F12 for the set-up; Esc starts the race", "Runden allein vor dem Rennen, mit F12 f\xfcr die Abstimmung; Esc startet das Rennen"));
        onoff(T("Damage", "Schaden"), &g_set.damage, 0, T("Crashes make the car slower and can end the race", "Unf\xe4lle machen das Auto langsamer und k\xf6nnen das Rennen beenden"));
        if (in_arcade())
            info(T("Weapons", "Waffen"), T("only with cars of class 9", "nur mit Autos der Klasse 9"));
        else
        {
            static const char *const en[3] = {"off", "all", "eight chosen"}, *const de[3] = {"aus", "alle", "acht gew\xe4hlt"};
            snprintf(value(T("Weapons", "Waffen"), &g_set.items, 0, 2, 1, MENU_LIST, T("Free from 15 s after the start; with eight chosen you pick your own", "Frei ab 15 s nach dem Start; bei acht gew\xe4hlten suchst du deine selbst aus"))->shown, 64, "%s", T(en, de)[g_set.items]);
            if (g_set.items == 1)
                snprintf(value(T("N.I.C.E. 1 weapons", "N.I.C.E.-1-Waffen"), &g_set.n1arms_off, 0, 1, 1, 0,
                               T("Ball bearings make the cars behind you slide, the deflector softens side hits", "Kugellager lassen Autos hinter dir rutschen, der Abweiser mildert Treffer von der Seite"))->shown,
                         64, "%s", g_set.n1arms_off ? T("off", "aus") : T("on", "an"));
            if (g_set.items == 2)
                go(T("Choose the weapons", "Waffen w\xe4hlen"), SCREEN_PICK, T("The eight that come along, fully loaded", "Die acht, die mitfahren, voll geladen"));
        }
        onoff("Nitro", &g_set.nitro, 0, T("Three times the power for all cars, but the engine gets hot", "Dreifache Kraft f\xfcr alle Autos, aber der Motor wird hei\xdf"));
        onoff(T("Solid trees", "Feste B\xe4ume"), &g_set.trees, 0, T("Off: cars drive through trees, as in the original", "Aus: Autos fahren durch B\xe4ume hindurch, wie im Original"));
        snprintf(value(T("Race length", "Rennl\xe4nge"), &g_set.bykm, 0, 1, 1, 0, "")->shown, 64, "%s", g_set.bykm ? (g_set.mph ? T("in miles", "in Meilen") : T("in kilometres", "in Kilometern")) : T("in laps", "in Runden"));
        snprintf(value(T("Engine power", "Motorleistung"), &g_set.realistic, 0, 1, 1, 0, T("Realistic: the real data of the cars, slower and with less grip", "Realistisch: echte Daten der Autos, langsamer und mit weniger Haftung"))->shown,
                 64, "%s", g_set.realistic ? T("realistic", "realistisch") : T("tuned", "ver\xe4ndert"));
        strcat(value(T("Gravity", "Schwerkraft"), &g_set.gravity, 100, 300, 10, 0, T("Normal is 180 %; with less the cars fly further", "Normal sind 180 %; mit weniger fliegen die Autos weiter"))->shown, " %");
        strcat(value(T("Grip", "Haftung"), &g_set.grip, 20, 100, 5, 0, T("Normal is 100 %; with less the cars slide", "Normal sind 100 %; mit weniger rutschen die Autos"))->shown, " %");
        snprintf(value(T("N.I.C.E. 1 jumps and loops", "N.I.C.E. 1: Spr\xfcnge und Loopings"), &g_set.n1plain, 0, 1, 1, 0,
                       T("Help keeps the cars on course over gaps and through loops", "Hilfe h\xe4lt die Autos \xfc" "ber L\xfc" "cken und in Loopings auf Kurs"))->shown,
                 64, "%s", g_set.n1plain ? T("plain N.I.C.E. 2 physics", "reine N.I.C.E.-2-Physik") : T("with help", "mit Hilfe"));
        onoff(T("N.I.C.E. 1 title pictures", "N.I.C.E. 1: Titelbilder"), &g_set.n1titles, 0, T("Before a race on its tracks or in its cars", "Vor einem Rennen auf seinen Strecken oder in seinen Autos"));
        onoff(T("N.I.C.E. 1 raised ground", "N.I.C.E. 1: Boden in der H\xf6he"), &g_set.n1land, 0, T("Villages and trees of the Track Pack stand on ground instead of hanging in the air", "D\xf6rfer und B\xe4ume des Track Packs stehen auf Boden, statt in der Luft zu h\xe4ngen"));
        go(T("Set-up", "Abstimmung"), SCREEN_TUNE, T("Springs, gears and tyres of your car", "Fahrwerk, Getriebe und Reifen deines Autos"));
        go(T("Back", "Zur\xfc" "ck"), GO_BACK, "");
        break;
    case SCREEN_TRIAL:
        start(T("Start", "Starten"), GO_DO + MENU_TRIAL, T("Always with normal power, gravity and grip, without damage", "Immer mit normaler Leistung, Schwerkraft und Haftung, ohne Schaden"), "");
        car_rows();
        weather();
        snprintf(value(T("Goal", "Ziel"), &g_set.goal, 0, 1, 1, 0, T("Training goes on until you end it", "Das Training l\xe4uft, bis du es beendest"))->shown, 64, "%s",
                 g_set.goal ? T("best race", "bestes Rennen") : T("best lap (training)", "beste Runde (Training)"));
        if (g_set.goal)
            snprintf(value(T("Laps", "Runden"), &g_set.triallaps, 1, 24, 1, 0, "")->shown, 64, "%d  (%.1f %s)", g_set.triallaps, in_unit(g_set.triallaps * g_lap_km), unit_name());
        ghost_row();
        go(T("Set-up", "Abstimmung"), SCREEN_TUNE, T("Springs, gears and tyres", "Fahrwerk, Getriebe und Reifen"));
        go(T("Back", "Zur\xfc" "ck"), GO_BACK, "");
        break;
    case SCREEN_TUNE: {
        static const char *const en[3][5] = {{"very soft", "soft", "normal", "hard", "very hard"}, {"very short", "short", "normal", "long", "very long"}, {"for the weather", "dry", "wet"}};
        static const char *const de[3][5] = {{"sehr weich", "weich", "normal", "hart", "sehr hart"}, {"sehr kurz", "kurz", "normal", "lang", "sehr lang"}, {"passend zum Wetter", "trocken", "nass"}};
        snprintf(value(T("Springs", "Fahrwerk"), &g_set.spring, -2, 2, 1, MENU_TUNE, T("Hard: the car leans less and jumps sooner", "Hart: Das Auto neigt sich weniger und springt eher"))->shown, 64, "%s", T(en, de)[0][g_set.spring + 2]);
        snprintf(value(T("Gears", "Getriebe"), &g_set.gears, -2, 2, 1, MENU_TUNE, T("Short: more thrust; long: more top speed", "Kurz: mehr Durchzug; lang: mehr Spitze"))->shown, 64, "%s", T(en, de)[1][g_set.gears + 2]);
        snprintf(value(T("Tyres", "Reifen"), &g_set.tyres, 0, 2, 1, MENU_TUNE, T("The wrong ones have 30 % less grip", "Die falschen haben 30 % weniger Haftung"))->shown, 64, "%s", T(en, de)[2][g_set.tyres]);
        go(g_depth ? T("Back", "Zur\xfc" "ck") : T("Drive on", "Weiterfahren"), GO_BACK, "");
        break;
    }
    case SCREEN_SIGN: sign_rows(); break;
    case SCREEN_ARCADE: arcade_rows(); break;
    case SCREEN_CARNEW: career_new_rows(); break;
    case SCREEN_CAREER: career_rows(); break;
    case SCREEN_SHOP: shop_rows(); break;
    case SCREEN_DEALER: dealer_rows(); break;
    case SCREEN_ARMS: arms_rows(); break;
    case SCREEN_PICK: pick_rows(); break;
    case SCREEN_SERIES: series_rows(); break;
    case SCREEN_SPONSOR: sponsor_rows(); break;
    case SCREEN_SEASON: season_rows(); break;
    case SCREEN_LADDER: ladder_rows(); break;
    case SCREEN_HUNT: hunt_rows(); break;
    case SCREEN_PLACES: place_rows(); break;
    case SCREEN_FAME: fame_rows(); break;
    case SCREEN_RECORDS:
        record_rows();
        break;
    case SCREEN_REPLAYS:
        for (i = 0; i < g_nrec; i++)
            go(g_rec[i].title, GO_DO + MENU_REPLAY, "");
        if (!g_nrec)
            add(ROW_OFF, T("No replays found", "Keine Replays gefunden"), "");
        go(T("Back", "Zur\xfc" "ck"), GO_BACK, "");
        break;
    case SCREEN_SETTINGS:
        go(T("Controls", "Steuerung"), SCREEN_KEYS, T("Assign keys and gamepad", "Tasten und Gamepad belegen"));
        go(T("Displays", "Anzeigen"), SCREEN_DISPLAY, T("Map, mirror, names and arrows in the race", "Karte, Spiegel, Namen und Pfeile im Rennen"));
        go(T("Sound", "Ton"), SCREEN_SOUND, T("Volumes and music", "Lautst\xe4rken und Musik"));
        go(T("Eddi and the clips", "Eddi und die Filme"), SCREEN_FILMS, T("When he speaks up, tips, and all clips of the game to watch", "Wann er sich meldet, Tipps und alle Filme des Spiels zum Ansehen"));
        if (n2d_extra()[0])
            onoff(T("Demo cars of 1998", "Demo-Autos 1998"), &g_set.demo, MENU_CARS, T("Two more cars, and the original names and looks of 19 others", "Zwei weitere Autos, dazu Originalnamen und -aussehen von 19 anderen"));
        else
            go(T("Add demo cars of 1998", "Demo-Autos 1998 laden"), GO_DO + MENU_IMPORT, T("From your own copy of the demo disc: ISO, ZIP or DATA1.CAB", "Aus deiner eigenen Demo-CD: ISO, ZIP oder DATA1.CAB"));
        n1_rows();
        onoff(T("Full screen", "Vollbild"), &g_set.full, MENU_PICTURE, T("Also F11 at any time", "Auch jederzeit mit F11"));
        snprintf(value(T("Shadows", "Schatten"), &g_set.shadows, 0, 2, 1, MENU_PICTURE, T("Trees, houses and cars shade the road; at night in the headlights", "B\xe4ume, H\xe4user und Autos werfen Schatten; nachts im Scheinwerferlicht"))->shown,
                 64, "%s", g_set.shadows > 1 ? T("fine", "fein") : g_set.shadows ? T("normal", "normal") : T("as in 1998", "wie 1998"));
        onoff(T("Dark corners", "Dunkle Ecken"), &g_set.corners, MENU_PICTURE, T("Less light where things meet", "Weniger Licht, wo Dinge aneinandersto\xdf" "en"));
        onoff(T("Glow", "Lichtschein"), &g_set.glow, MENU_PICTURE, T("Around lamps, sun and explosions", "Um Lampen, Sonne und Explosionen"));
        onoff(T("Bright light (HDR)", "Helles Licht (HDR)"), &g_set.hdr, MENU_PICTURE, T("Sun, lamps and explosions outshine white", "Sonne, Lampen und Explosionen sind heller als Wei\xdf"));
        snprintf(value(T("Paint and windows", "Lack und Scheiben"), &g_set.gloss, 0, 2, 1, MENU_PICTURE, T("Cars mirror the track, the sky and the others", "Autos spiegeln Strecke, Himmel und die anderen"))->shown,
                 64, "%s", g_set.gloss > 1 ? T("mirroring, fine", "spiegelnd, fein") : g_set.gloss ? T("mirroring", "spiegelnd") : T("as in 1998", "wie 1998"));
        onoff(T("Atmosphere", "Atmosph\xe4re"), &g_set.air, MENU_PICTURE, T("Haze, shafts of light, lit smoke, explosions light up the road", "Dunst, Lichtstrahlen, beleuchteter Rauch, Explosionen erhellen die Stra\xdf" "e"));
        onoff(T("Light in the room", "Licht im Raum"), &g_set.vol, MENU_PICTURE, T("Sunbeams in the air; needs atmosphere and shadows", "Sonnenstrahlen in der Luft; braucht Atmosph\xe4re und Schatten"));
        snprintf(value(T("Nature", "Natur"), &g_set.nature, 0, 2, 1, MENU_PICTURE, T("Grass beside the road, wind in the trees, fine surface of road and rock", "Gras am Stra\xdf" "enrand, Wind in den B\xe4umen, feine Oberfl\xe4" "chen"))->shown,
                 64, "%s", g_set.nature > 1 ? T("alive, dense grass", "lebendig, dichtes Gras") : g_set.nature ? T("alive", "lebendig") : T("as in 1998", "wie 1998"));
        onoff(T("Wet road", "Nasse Stra\xdf" "e"), &g_set.wet, MENU_PICTURE, T("The road mirrors in the rain", "Die Stra\xdf" "e spiegelt bei Regen"));
        onoff(T("Street lamps", "Stra\xdf" "enlampen"), &g_set.streetlamps, MENU_PICTURE, T("Shine in the evening and at night", "Leuchten am Abend und in der Nacht"));
        onoff(T("Lens reflections", "Linsenreflexe"), &g_set.flares, MENU_PICTURE, T("When the camera looks into the sun", "Wenn die Kamera in die Sonne schaut"));
        snprintf(value(T("Picture sharpness", "Bildsch\xe4rfe"), &g_set.scale, 2, 16, 1, MENU_PICTURE,
                       T("Above 100 % is sharper and slower", "\xdc" "ber 100 % ist sch\xe4rfer und langsamer"))->shown,
                 64, "%d %%", g_set.scale * 25);
        snprintf(value(T("Smooth edges", "Kantengl\xe4ttung"), &g_set.aa, 0, 3, 1, MENU_PICTURE, T("Multisampling", "Multisampling"))->shown, 64, g_set.aa ? "%dx" : T("off", "aus"), 1 << g_set.aa);
        onoff(T("Calm edges far away", "Ruhige Kanten in der Ferne"), &g_set.calm, MENU_PICTURE, T("Fine things far away stop flickering", "Feines in der Ferne flimmert nicht mehr"));
        onoff(T("Finer cars", "Feinere Autos"), &g_set.fine, MENU_PICTURE, T("Round wheels and smoother bodies, computed from the original's models", "Runde R\xe4" "der und weichere Karosserien, aus den Originalmodellen berechnet"));
        onoff(T("Dents", "Beulen"), &g_set.dents, MENU_PICTURE, T("Hard hits push the body in, as in the original; needs damage in the race options", "Harte Treffer dr\xfc" "cken das Blech ein, wie im Original; braucht Schaden in den Rennoptionen"));
        onoff(T("Mud and rain on the cars", "Schmutz und N\xe4sse am Auto"), &g_set.grime, MENU_PICTURE, T("Driving off the road leaves mud on the car", "Fahrten neben der Stra\xdf" "e machen das Auto schmutzig"));
        onoff(T("Spray", "Spritzwasser"), &g_set.spray, MENU_PICTURE, T("In the rain the wheels throw up water", "Bei Regen werfen die R\xe4" "der Wasser auf"));
        onoff(T("Heat shimmer", "Hitzeflimmern"), &g_set.heat, MENU_PICTURE, T("Hot air over the far road and behind the cars", "Hei\xdf" "e Luft \xfc" "ber der fernen Stra\xdf" "e und hinter den Autos"));
        onoff(T("Film look", "Kino-Look"), &g_set.film, MENU_PICTURE, T("TV cameras of replays and the car in the menus: lens blur, colour, darker corners", "TV-Kameras der Wiederholungen und das Auto im Men\xfc: Tiefensch\xe4rfe, Farbe, dunklere Ecken"));
        onoff(T("Relief", "Relief"), &g_set.relief, MENU_PICTURE, T("Rock, walls and road get depth in the sunlight", "Fels, Mauern und Stra\xdf" "e bekommen Tiefe im Sonnenlicht"));
        onoff(T("HD textures", "HD-Texturen"), &g_set.hdtex, MENU_PICTURE, T("From the HD add-on; counts from the next track on", "Vom HD-Zusatz; gilt ab der n\xe4" "chsten Strecke"));
        if (hd_tool_there()) {                           /* the HD add-on lies beside the program */
            static char label[96], help[160];
            hd_state h;
            hd_progress(&h);
            if (h.running)
                snprintf(label, sizeof label, T("Making HD textures: %d / %d", "HD-Texturen entstehen: %d / %d"), h.done + h.failed, h.total),
                snprintf(help, sizeof help, "%s", T("Stop; what is done stays. Goes on while you drive", "Anhalten; Fertiges bleibt. L\xe4uft auch beim Fahren weiter"));
            else
                snprintf(label, sizeof label, "%s", T("Make HD textures", "HD-Texturen erstellen")),
                snprintf(help, sizeof help, "%.*s", h.why[0] ? (g_set.german && strchr(h.why, '|') ? 120 : strchr(h.why, '|') ? (int)(strchr(h.why, '|') - h.why) : 120) : 160,
                         h.why[0] ? (g_set.german && strchr(h.why, '|') ? strchr(h.why, '|') + 1 : h.why)
                                                  : h.finished ? (h.failed ? T("Done; some pictures failed, try them again", "Fertig; einige Bilder misslangen, erneut versuchen") : T("Done; makes only what is missing", "Fertig; macht nur, was fehlt"))
                                                  : T("Makes every picture larger, once; takes minutes up to hours", "Vergr\xf6\xdf" "ert alle Bilder, einmalig; dauert Minuten bis Stunden"));
            go(label, GO_DO + MENU_HDMAKE, help);
        }
        onoff(T("Eye adaptation", "Augenanpassung"), &g_set.eye, MENU_PICTURE, T("Coming out of a dark tunnel dazzles", "Die Ausfahrt aus dem dunklen Tunnel blendet"));
        snprintf(value(T("Motion blur", "Bewegungsunsch\xe4rfe"), &g_set.blur, 0, 2, 1, MENU_PICTURE, T("What moves fast is smeared along its way", "Was sich schnell bewegt, verschwimmt entlang seines Weges"))->shown,
                 64, "%s", g_set.blur > 1 ? T("strong", "stark") : g_set.blur ? T("light", "leicht") : T("off", "aus"));
        onoff(T("Wait for the display", "Bildsynchronisation"), &g_set.vsync, 0, T("Avoids torn pictures", "Verhindert zerrissene Bilder"));
        onoff(T("Show frame rate", "Bildrate anzeigen"), &g_set.fps, 0, "");
        snprintf(value(T("Language", "Sprache"), &g_set.german, 0, 1, 1, 0, "Deutsch / English")->shown, 64, "%s", T("English", "Deutsch"));
        go(T("Back", "Zur\xfc" "ck"), GO_BACK, "");
        break;
    case SCREEN_FILMS: film_rows(); break;
    case SCREEN_SOUND:
        info(T("Output", "Ausgabe"), audio_device()[0] ? audio_device() : T("no device", "kein Ger\xe4t"));
        percent(T("Sound effects", "Ger\xe4usche"), &g_set.effects, T("All sounds of the race", "Alle Ger\xe4usche im Rennen"));
        percent(T("Other cars", "Andere Autos"), &g_set.others, T("Their engines compared with your own", "Ihre Motoren im Vergleich zum eigenen"));
        percent(T("Surroundings", "Umgebung"), &g_set.track_sounds, T("Birds, water, spectators", "V\xf6gel, Wasser, Zuschauer"));
        percent(T("Music", "Musik"), &g_set.music, T("In the race, the titles chosen below", "Im Rennen, die unten gew\xe4hlten Titel"));
        go(T("Titles and folder", "Titel und Ordner"), SCREEN_MUSIC, T("Soundtracks of N.I.C.E. 1 and 2, your own music", "Soundtracks von N.I.C.E. 1 und 2, eigene Musik"));
        percent(T("Menu sounds", "Men\xfckl\xe4nge"), &g_set.sounds, "");
        onoff(T("Announcements", "Ansagen"), &g_set.speaker, MENU_SOUND, T("Radio messages on position and damage", "Funkspr\xfc" "che zu Platz und Schaden"));
        go(T("Back", "Zur\xfc" "ck"), GO_BACK, "");
        break;
    case SCREEN_DISPLAY:
        onoff(T("All displays", "Alle Anzeigen"), &g_set.display, 0, T("F8 in the race", "F8 im Rennen"));
        onoff(T("Track map", "Streckenkarte"), &g_set.map, 0, T("F2 in the race", "F2 im Rennen"));
        onoff(T("Rear-view mirror", "R\xfc" "ckspiegel"), &g_set.mirror, 0, T("F3 in the race", "F3 im Rennen"));
        onoff(T("Drivers' names", "Fahrernamen"), &g_set.names, 0, T("F4 in the race", "F4 im Rennen"));
        onoff(T("Damage", "Schadensanzeige"), &g_set.wear, 0, T("White: sound, red: nearly broken; only in races with damage", "Wei\xdf: heil, rot: fast kaputt; nur in Rennen mit Schaden"));
        snprintf(value(T("Speed", "Geschwindigkeit"), &g_set.mph, 0, 1, 1, 0, "")->shown, 64, "%s", g_set.mph ? "mph" : "km/h");
        onoff(T("See-through ghost", "Durchsichtiger Geist"), &g_set.clearghost, 0, T("In the time attack", "Beim Zeitfahren"));
        onoff(T("Curve arrows", "Kurvenpfeile"), &g_set.arrows, 0, T("Red: too fast for the curves ahead", "Rot: zu schnell f\xfcr die n\xe4" "chsten Kurven"));
        go(T("Back", "Zur\xfc" "ck"), GO_BACK, "");
        break;
    case SCREEN_QUIT:
        go(T("No, stay", "Nein, bleiben"), GO_BACK, "");
        go(T("Yes, quit", "Ja, beenden"), GO_DO + MENU_QUIT, "");
        break;
    case SCREEN_KEYS:
        snprintf(value(T("Gears", "Schaltung"), &g_set.manual, 0, 1, 1, 0, T("From the next race on", "Ab dem n\xe4" "chsten Rennen"))->shown, 64, "%s", g_set.manual ? T("manual", "manuell") : T("automatic", "Automatik"));
        {
            row *r = value(T("Controller", "Controller"), &g_set.controller, 0, 4, 1, MENU_RUMBLE, T("Which one drives. Automatic: the one used last. In the menus all of them work", "Welcher f\xe4hrt. Automatisch: der zuletzt benutzte. In den Men\xfcs gehen alle"));
            if (g_set.controller && pad_chosen() >= 0)
                snprintf(r->shown, 64, "%.31s", pad_name(pad_chosen()));
            else if (g_set.controller)
                snprintf(r->shown, 64, "%s", T("the chosen one is not connected", "der gew\xe4hlte ist nicht verbunden"));
            else if (g_pad_now >= 0)
                snprintf(r->shown, 64, T("automatic (%.19s)", "automatisch (%.19s)"), pad_name(g_pad_now));
            else
                snprintf(r->shown, 64, "%s", T("automatic, none connected", "automatisch, keiner verbunden"));
        }
        snprintf(value(T("Gamepad shakes", "Gamepad-Vibration"), &g_set.rumble, 0, 100, 10, MENU_RUMBLE, T("Blows, rough ground and sliding, as strong as they are", "St\xf6\xdf" "e, holpriger Boden und Rutschen, je st\xe4rker, desto mehr"))->shown,
                 64, g_set.rumble ? "%d %%" : T("off", "aus"), g_set.rumble);
        onoff(T("Reverse with the brake", "R\xfc" "ckw\xe4rts per Bremse"), &g_set.brakeback, 0, T("Off: the reverse gear is put in by hand; from the next race on", "Aus: Der R\xfc" "ckw\xe4rtsgang wird von Hand eingelegt; ab dem n\xe4" "chsten Rennen"));
        go(T("Keyboard", "Tastatur belegen"), SCREEN_KEYBOARD, T("Which keys drive; the gamepad stays as it is", "Welche Tasten fahren; das Gamepad bleibt, wie es ist"));
        go(T("Gamepad", "Gamepad belegen"), SCREEN_PAD, T("Which buttons and sticks drive; the keyboard stays as it is", "Welche Kn\xf6pfe und Sticks fahren; die Tastatur bleibt, wie sie ist"));
        info(T("Displays", "Anzeigen"), T("F2 map, F3 mirror, F4 names, F7 arrows, F8 all", "F2 Karte, F3 Spiegel, F4 Namen, F7 Pfeile, F8 alle"));
        info(T("Mark for the log", "Stelle merken"), T("F6, Ctrl+Shift+I  /  right stick", "F6, Strg+Umschalt+I  /  rechter Stick"));
        info("Pause", T("Esc    /  Start", "Esc    /  Start"));
        go(T("Back", "Zur\xfc" "ck"), GO_BACK, "");
        break;
    case SCREEN_KEYBOARD: case SCREEN_PAD: bind_rows(g_screen == SCREEN_PAD); break;
    case SCREEN_MUSIC: music_rows(); break;
    case SCREEN_CONTENT: content_rows(); break;
    case SCREEN_STATS: stats_rows(); break;
    case SCREEN_ACCOUNT: account_rows(); break;
    case SCREEN_HALT:
        go(T("Continue", "Weiter"), GO_DO + MENU_RESUME, "");
        if (g_event == 7)
            go(T("Back to the dealer", "Zur\xfc" "ck zum Autohaus"), GO_DO + MENU_DEALER, T("Ends the test drive", "Beendet die Probefahrt"));
        if (g_event == 1 || g_event == 2)
            go(T("Set-up", "Abstimmung"), SCREEN_TUNE, T("Also with F12", "Auch mit F12"));
        if (g_event == 1)
            go(T("End the training", "Training beenden"), GO_DO + MENU_FINISH, T("Shows the result; from there you can save the replay", "Zeigt das Ergebnis; dort l\xe4sst sich das Replay speichern"));
        if (g_event < 3)
            if (g_lan.phase < LAN_LOBBY)
            go(T("Start again", "Neu starten"), GO_DO + MENU_START, T("The same from the start", "Dasselbe von vorne"));
        go(T("Settings", "Einstellungen"), SCREEN_SETTINGS, T("Picture, sound and language", "Bild, Ton und Sprache"));
        if (g_lan.phase >= LAN_LOBBY)
            go(T("Give up", "Aufgeben"), GO_DO + MENU_GIVEUP, T("The computer drives your car to the finish", "Der Computer f\xe4hrt dein Auto ins Ziel"));
        else if (g_event >= 3 && g_event < 7)
            go(T("Give up", "Aufgeben"), GO_DO + MENU_GIVEUP, T("Counts as the last place", "Z\xe4hlt als letzter Platz"));
        else
            go(T("Main menu", "Hauptmen\xfc"), GO_DO + MENU_LEAVE, T("Ends the race", "Beendet das Rennen"));
        break;
    case SCREEN_RESULT:
        for (i = 0; i < g_nresult; i++) {
            static char label[8][40];
            char a[24], b[24];
            const menu_result *r = &g_result[i];
            snprintf(label[i], sizeof label[i], "%d.  %s", i + 1, r->mine ? T("You", "Du") : r->name);
            clock_text(b, r->best);
            info(label[i], "");
            snprintf(g_row[g_nrow - 1].shown, 64, "%s   %s%s   %.30s", r->time > 0 ? clock_text(a, r->time) : r->out == 2 ? T("caught", "gefangen") : r->out == 3 ? T("survived", "\xfc" "berlebt") : r->out ? T("out", "ausgefallen") : g_event == 1 ? T("Training:", "Training:") : T("on the road", "unterwegs"),
                     r->best > 0 ? T("lap ", "Runde ") : "", r->best > 0 ? b : "", r->car);
            g_row[g_nrow - 1].does = r->mine;
        }
        for (i = 0; i < g_notes; i++)
            add(ROW_INFO, g_note[i], "")->does = 1;
        if (g_event >= 3)
            go(T("Go on", "Weiter"), GO_DO + MENU_PLACES, T("To the standings", "Zur Platzierung"));
        go(T("Watch the race", "Rennen ansehen"), GO_DO + MENU_WATCH, T("The whole race as a replay", "Das ganze Rennen als Replay"));
        if (g_saved > 0)
            add(ROW_OFF, T("Replay is saved", "Replay ist gespeichert"), "");
        else if (g_home[0])
            go(g_saved ? T("Saving failed, try again", "Speichern fehlgeschlagen, nochmal") : T("Save the replay", "Replay speichern"), GO_DO + MENU_SAVE, T("Later under Replays in the main menu", "Sp\xe4ter unter Replays im Hauptmen\xfc"));
        if (g_event < 3) {
            go(g_lan.phase >= LAN_LOBBY ? T("Back to the lobby", "Zur\xfc" "ck in die Lobby") : T("Race again", "Nochmal fahren"), GO_DO + MENU_START, "");
            if (g_lan.phase < LAN_LOBBY)
                go(T("Main menu", "Hauptmen\xfc"), GO_DO + MENU_LEAVE, "");
        }
        break;
    case SCREEN_FAILED:
        add(ROW_INFO, g_problem, "");
        go(T("Main menu", "Hauptmen\xfc"), GO_DO + MENU_LEAVE, "");
        break;
    case SCREEN_PAUSE:
        go(T("Continue", "Weiter"), GO_DO + MENU_RESUME, "");
        weather();
        go(T("Settings", "Einstellungen"), SCREEN_SETTINGS, T("Picture, sound and language", "Bild, Ton und Sprache"));
        go(T("Main menu", "Hauptmen\xfc"), GO_DO + MENU_LEAVE, "");
        break;
    }
    if (g_at >= g_nrow)
        g_at = g_nrow - 1;
}

static void show_focus(void)
{
    int at = g_at - g_pin;
    if (at < g_top)
        g_top = at < 0 ? 0 : at;
    if (at >= g_top + ROWS)
        g_top = at - ROWS + 1;
}

static void noise(const char *name)
{
    static uint8_t *now;                                 /* stays until the next one: it is played from here */
    uint8_t *b;
    char path[300];
    size_t n, i, bits = 8;
    snprintf(path, sizeof path, "%s\\FE_Sound\\%s.wav", g_game_dir, name);
    if (!g_set.sounds || (b = n2d_load_file(path, &n)) == NULL)
        return;
    for (i = 12; i + 8 <= n;) {                          /* the volume goes into the samples, Windows has none for this */
        uint32_t size;
        memcpy(&size, b + i + 4, 4);
        size = size > n - i - 8 ? (uint32_t)(n - i - 8) : size;
        if (!memcmp(b + i, "fmt ", 4) && size >= 16)
            bits = b[i + 8 + 14];
        else if (!memcmp(b + i, "data", 4)) {
            uint8_t *s = b + i + 8;
            size_t k;
            for (k = 0; bits == 8 && k < size; k++)
                s[k] = (uint8_t)(128 + (s[k] - 128) * g_set.sounds / 100);
            for (k = 0; bits == 16 && k + 1 < size; k += 2) {
                int16_t v;
                memcpy(&v, s + k, 2), v = (int16_t)(v * g_set.sounds / 100), memcpy(s + k, &v, 2);
            }
            break;
        }
        i += 8 + size + (size & 1);
    }
    PlaySoundA(NULL, NULL, 0);
    free(now);
    now = b;
    PlaySoundA((const char *)b, NULL, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
}

static void enter(int screen, int at)
{
    int i;
    if (screen == SCREEN_REPLAYS)
        find_replays();
    for (i = 0; i < 3 && screen == SCREEN_CAREER && g_screen == SCREEN_MAIN && g_car_game.use[g_class] < 0; i++)
        if (g_car_game.use[i] >= 0)                      /* open a class that can be driven */
            g_class = i;
    if (g_screen == SCREEN_QUIT && screen != SCREEN_QUIT)
        eddi_once(5, "allgem05");                        /* "You do not know what you want" */
    g_screen = screen, g_at = at, g_top = 0, g_fresh = 1;
    g_catch = 0, g_catch_help[0] = 0;
    if (screen == SCREEN_MUSIC || screen == SCREEN_CONTENT)
        music_find(g_game_dir);
    if (screen == SCREEN_RACE)
        eddi_once(0, "anfang04");
    if (screen == SCREEN_SIGN)
        eddi_once(1, "anfang01");
    if (screen == SCREEN_CARNEW && g_car_game.on)
        eddi_say("willis11");
    if (screen == SCREEN_CAREER && g_car_game.on)
        career_remarks();
    if (screen == SCREEN_SHOP)
        career_shop_remarks();
    if (screen == SCREEN_ARCADE || screen == SCREEN_MAIN)
        g_after_race = 0;
    if (screen == SCREEN_MAIN)
        g_after = 0;
    if (screen == SCREEN_SIGN)
        g_new_per = g_arc.per, g_blank = 0;
    if (screen == SCREEN_MAIN || screen == SCREEN_CAREER)
        g_after_career = 0;
    if (screen == SCREEN_DEALER)
        g_deal_class = g_class, g_deal = 0;
    if (screen == SCREEN_SPONSOR)
        g_offer = g_car_game.sponsor < 0 ? 0 : g_car_game.sponsor;
    build();
    while (g_at < g_nrow - 1 && FIXED(g_row[g_at]))
        g_at++;
    show_focus();
}

void menu_open(int screen) { g_depth = 0, enter(screen, 0); }

void menu_dealer(void)                                   /* as if coming from the career; the car stays chosen */
{
    int cls = g_deal_class, deal = g_deal;
    g_depth = 1, g_from[0] = SCREEN_CAREER, g_from_at[0] = 0;
    enter(SCREEN_DEALER, 0);
    g_deal_class = cls, g_deal = deal;
    build();
}

static int entered(void) { return g_screen == SCREEN_ARCADE || g_screen == SCREEN_HUNT || g_screen == SCREEN_SERIES || g_screen == SCREEN_CAREER ? MENU_TRACK : g_screen == SCREEN_SHOP || g_screen == SCREEN_DEALER ? MENU_CAR : MENU_NOTHING; }

static int back(void)
{
    noise("Cancel");
    if (g_depth) {
        g_depth--;
        enter(g_from[g_depth], g_from_at[g_depth]);
        settings_save();
        if (entered())
            return entered();
    } else if (g_screen == SCREEN_PAUSE || g_screen == SCREEN_HALT || g_screen == SCREEN_TUNE)
        return MENU_RESUME;
    else if (g_screen == SCREEN_RESULT && g_event >= 3)
        return MENU_PLACES;
    else if (g_screen == SCREEN_PLACES && g_arc.on)
        return MENU_ARCADE;
    else if (g_screen == SCREEN_RESULT || g_screen == SCREEN_FAILED || g_screen == SCREEN_ARCADE || g_screen == SCREEN_PLACES || g_screen == SCREEN_CAREER || g_screen == SCREEN_CARNEW)
        return MENU_LEAVE;
    else if (g_screen == SCREEN_SEASON)
        return MENU_CAREER;
    else if (g_screen == SCREEN_LAN || g_screen == SCREEN_LOBBY)
        return MENU_LANLEAVE;
    else {
        g_from[g_depth] = g_screen, g_from_at[g_depth++] = g_at;
        enter(SCREEN_QUIT, 0);
    }
    return MENU_NOTHING;
}

static int home(void)                                    /* back to the row that starts the race */
{
    int did = back();
    g_at = g_top = 0;
    return did;
}

static int goes_round(const row *r)                     /* lists go round; numbers and switches stop at their ends */
{
    return r->does == MENU_TRACK || r->does == MENU_CAR || r->does == MENU_LOOK || r->does == MENU_TABLE || r->does == MENU_LIST;
}
static int can_go(const row *r, int dir)                 /* the arrow of this side is shown active */
{
    int n = *r->value + dir * r->step;
    if (r->value == &g_set.controller)
        return pad_next(n - dir, dir) != n - dir;
    return goes_round(r) || (n >= r->min && n <= r->max);
}
static int change_by(int dir, int round)                 /* round: Enter or a click on the row turns a switch round */
{
    row *r = &g_row[g_at];
    int does = r->does, n;
    if (r->kind != ROW_VALUE)
        return MENU_NOTHING;
    n = *r->value + dir * r->step;
    if (n < r->min || n > r->max)
        n = goes_round(r) || (round && r->max - r->min == 1) ? (n < r->min ? r->max : r->min) : *r->value;
    if (r->value == &g_set.controller)
        n = pad_next(*r->value, dir);                    /* only those that are there */
    if (n == *r->value)
        return MENU_NOTHING;
    *r->value = n;
    if (r->value == &g_set.controller)
        pad_choose(n);
    noise("Menu");
    if (r->value == &g_pick_car && n < g_nwon)
        g_set.car = g_won[n];
    if (r->value >= g_title_on && r->value < g_title_on + 96) {      /* a title of the soundtracks */
        const music_title *t;
        int k = (int)(r->value - g_title_on);
        if (k < music_titles(&t) && t[k].source != MUSIC_OWN)
            g_set.music_off[t[k].source] = (g_set.music_off[t[k].source] & ~(1 << (t[k].index & 31))) | (!n << (t[k].index & 31));
    }
    if (r->value == &g_paint_all)
        g_set.old = n >= g_cars[g_set.car].paints, g_set.paint = n - (g_set.old ? g_cars[g_set.car].paints : 0);
    if ((r->value == &g_set.car || r->value == &g_pick_car) && g_set.paint >= menu_paints(g_set.car))
        g_set.paint = 0;
    if (r->value == &g_pick_own && n < g_nown)
        g_car_game.use[g_class] = g_own[n], career_save();
    if (r->value == &g_ko)
        career_mode(n);
    if (r->value == &g_pick_driver)
        career_driver(n);
    if (r->value == &g_deal_class)
        g_deal = 0;
    if (r->value == &g_sky)
        g_set.random = g_sky == 8, g_set.weather = g_sky == 8 ? g_set.weather : g_sky;
    build();
    return does < MENU_TABLE ? does : MENU_NOTHING;
}
static int change(int dir) { return change_by(dir, 0); }

static int choose(void)
{
    const row *r = &g_row[g_at];
    if (r->kind == ROW_VALUE)
        return change_by(1, 1);
    if (r->kind != ROW_GO)
        return MENU_NOTHING;
    if (r->go == GO_BACK)
        return back();
    if (r->go == DO_BIND) {
        g_catch = 1 + (g_screen == SCREEN_PAD), g_catch_what = r->min, g_catch_help[0] = 0;
        build();
        return MENU_NOTHING;
    }
    if (r->go == DO_BIND_DEFAULT) {
        bind_default(g_screen == SCREEN_PAD), g_catch_help[0] = 0;
        settings_save(), build();
        return MENU_NOTHING;
    }
    if (r->go == DO_TIP) {
        eddi_tip(), build();
        return MENU_NOTHING;
    }
    if (r->go == DO_FILM) {
        const film_info *f;
        if (r->min < film_list(&f))
            career_show(f[r->min].path);
        return MENU_NOTHING;
    }
    if (r->go == DO_TALK) {
        char clip[64];
        career_about(g_talk[g_at], "EddiAVI", clip, sizeof clip);
        if (clip[0])
            career_show(clip);
        if (rand() % 4 == 0)
            eddi_say("willis02|willis06|willis10");
        return MENU_NOTHING;
    }
    if (r->go == DO_TEST)
        return career_test(g_cars[g_set.car].dir) ? MENU_TEST : MENU_NOTHING;
    if (r->go == GO_DO + MENU_REMOVE && g_sure_seat != r->does - 2) {
        g_sure_seat = r->does - 2, g_sure_at = g_at;
        return MENU_NOTHING;
    }
    if (r->go == GO_DO + MENU_SEASONEND && g_sure_end != g_at) {
        g_sure_end = g_at;
        return MENU_NOTHING;
    }
    if (r->go >= DO_REPAIR) {
        int was = r->go;
        if (was == DO_HIRE || (was == DO_BUY && g_deal_class == 3)) {
            int n = g_car_game.ncar;
            career_do(was);
            return g_car_game.ncar > n ? home() : MENU_NOTHING;
        }
        career_do(was);
        if (was == DO_BUY || was == DO_SELL)
            return career_mine() || was == DO_SELL ? home() : MENU_NOTHING;
        if (was == DO_SIGN)
            return home();
        build();
        while (g_at > 0 && FIXED(g_row[g_at]))
            g_at--;
        return MENU_NOTHING;
    }
    noise("Select");
    if (r->go >= GO_DO) {
        if (r->go == GO_DO + MENU_REPLAY)
            g_chosen = g_at;
        settings_save();
        return r->go - GO_DO;
    }
    if (g_depth < 8)
        g_from[g_depth] = g_screen, g_from_at[g_depth++] = g_at;
    enter(r->go, 0);
    return entered();
}

int menu_key(int key)
{
    int n = g_at;
    if (g_catch) {                                       /* only a way out */
        if (key == KEY_BACK)
            menu_caught(0);
        return MENU_NOTHING;
    }
    switch (key) {
    case KEY_UP: case KEY_DOWN:
        do
            n = (n + (key == KEY_UP ? g_nrow - 1 : 1)) % g_nrow;
        while (FIXED(g_row[n]) && n != g_at);
        g_at = n;
        noise("Klick");
        show_focus();
        return MENU_NOTHING;
    case KEY_LEFT: return change(-1);
    case KEY_RIGHT: return change(1);
    case KEY_OK: return choose();
    case KEY_BACK: return back();
    }
    return MENU_NOTHING;
}

void menu_wheel(int lines)
{
    int most = g_nrow - g_pin > ROWS ? g_nrow - g_pin - ROWS : 0;
    g_top -= lines;
    g_top = g_top < 0 ? 0 : g_top > most ? most : g_top;
}

#define ROW_W 760.0f
#define VALUE_X 300.0f
int menu_mouse(int mx, int my, int w, int h, int click)
{
    float x = mx * 720.0f / h, y = my * 720.0f / h;
    int i = (int)floorf((y - LIST_Y) / row_h);
    (void)w;
    if (g_catch) {
        if (click)
            menu_caught(0);
        return MENU_NOTHING;
    }
    if (g_pin && y >= row_y && y < row_y + row_h + 6)
        i = 0;
    else if (i < 0 || i >= ROWS)
        return MENU_NOTHING;
    else
        i += g_top + g_pin;
    if (i >= g_nrow || x > ROW_W || FIXED(g_row[i]))
        return MENU_NOTHING;
    if (i != g_at)
        g_at = i, noise("Klick");
    if (!click)
        return MENU_NOTHING;
    return g_row[i].kind == ROW_VALUE ? (x > VALUE_X - 10 && x < VALUE_X + 30 ? change(-1) : x > ROW_W - 72 ? change(1) : change_by(1, 1)) : choose();
}

const char *menu_new_arcade(void)
{
    g_arc.per = g_new_per, g_arc.kind = 1, g_pick = 0;
    return arcade_new();
}
int menu_typing(void) { return g_at < g_nrow && g_row[g_at].kind == ROW_TEXT; }
void menu_char(int c)
{
    size_t n = strlen(g_arc.name);
    if (!menu_typing())
        return;
    if (g_screen == SCREEN_LAN && g_row[g_at].does == 1) {
        n = strlen(g_word);
        if (c == 8 && n)
            g_word[n - 1] = 0;
        else if (c >= 32 && c < 127 && n < LAN_WORD)     /* signs every keyboard layout writes the same */
            g_word[n] = (char)c, g_word[n + 1] = 0;
        return;
    }
    if (c == 8) {
        if (n && !g_blank)
            g_arc.name[n - 1] = 0, g_blank = n == 1;
    } else if (c >= 32 && c != 127 && c < 256 && !(c >= 128 && c < 160) && c != ';') {
        if (g_blank)
            n = 0, g_blank = 0;
        if (n < 15)
            g_arc.name[n] = (char)c, g_arc.name[n + 1] = 0;
    }
}
int menu_shows_car(void)
{
    if (g_screen == SCREEN_SHOP || g_screen == SCREEN_DEALER)
        return 1;
    return (g_screen == SCREEN_RACE || g_screen == SCREEN_CAREER || g_screen == SCREEN_TRIAL || g_screen == SCREEN_ARCADE || (g_screen == SCREEN_LOBBY && g_lan.phase == LAN_LOBBY)) && g_row[g_at].does == MENU_CAR;
}
const char *menu_replay(void) { return g_chosen < g_nrec ? g_rec[g_chosen].path : ""; }

/* ---- drawing ---- */
static void measure(int w, int h) { g_wide = 720.0f * w / h, g_px = h / 720.0f; }

static void key_sign(float x, float y, const float *c, float a)      /* 34 x 16 */
{
    box(x, y, 14, 3, -1, c[0], c[1], c[2], a), box(x, y + 13, 14, 3, -1, c[0], c[1], c[2], a);
    box(x, y + 3, 3, 10, -1, c[0], c[1], c[2], a), box(x + 11, y + 3, 3, 10, -1, c[0], c[1], c[2], a);
    box(x + 14, y + 6, 20, 4, -1, c[0], c[1], c[2], a);
    box(x + 25, y + 10, 3, 5, -1, c[0], c[1], c[2], a), box(x + 31, y + 10, 3, 5, -1, c[0], c[1], c[2], a);
}

static void ladder(void)                                 /* four steps, on each the three classes */
{
    const float foot = 628, wide = (g_wide - 96) / 4;
    char s[40];
    int l, c, was = g_class;
    for (l = 0; l < 4; l++) {
        float x = 48 + l * wide, y = 452 - 62.0f * l, w = wide - 6;
        box(x, y, w, foot - y, -1, 0.05f, 0.07f, 0.13f, 0.82f);
        box(x, y, w, 5, -1, cyan[0], cyan[1], cyan[2], 0.9f);
        text_at(&g_title, x + 12, y + 8, 32, league_name(l), cyan, 1);
        snprintf(s, sizeof s, T("Track bonus x %.1f", "Streckenzuschlag x %.1f"), career_prize(l));
        if (g_set.german && strchr(s, '.'))
            *strchr(s, '.') = ',';
        text_at(&g_text, x + 12, y + 43, 20, s, grey, 1);
        for (c = 0; c < 3; c++) {
            int here = g_car_game.c[c].league == l, key = g_car_game.keys >> (c * 4 + l) & 1;
            float at = y + 70 + 34 * c, size;
            box(x + 6, at, w - 12, 31, -1, here ? 0.55f : 0.2f, here ? 0.36f : 0.22f, here ? 0 : 0.28f, 0.85f);
            if (here)
                box(x + 6, at, 5, 31, -1, orange[0], orange[1], orange[2], 1);
            g_class = c, snprintf(s, sizeof s, T("%s   place %d", "%s   Platz %d"), class_name(c), career_standing(0));
            if (!here)
                snprintf(s, sizeof s, "%s", class_name(c));
            size = text_width(&g_text, s, 23) > w - 76 ? 23 * (w - 76) / text_width(&g_text, s, 23) : 23;
            text_at(&g_text, x + 18, at + (27 - size) / 2, size, s, here ? white : grey, 1);
            key_sign(x + w - 48, at + 8, key ? orange : grey, key ? 1 : 0.35f);
        }
    }
    g_class = was;
}

static void figure(int d)                                /* the driver at the right, as the original shows him when signing on */
{
    static const float cut[4] = {0.28f, 0.085f, 0.84f, 1}, full[4] = {1, 1, 1, 1};
    static int tex = -1, shown = -1;
    const float high = 440, wide = 195, x = g_wide - wide - 14 - (g_wide - 960) * 0.25f, y = 122;
    char s[80], a[24], b[32];
    float size;
    if (d < 0)
        return;
    if (d != shown) {
        size_t n;
        uint8_t *f;
        n2d_image im;
        career_about(d, "Bildindex", a, sizeof a);
        snprintf(s, sizeof s, "MSchaft\\Fahrer_g\\%s.tga", a), shown = d;
        if ((f = n2d_load(s, &n)) != NULL && n2d_tga(f, n, &im))
            tex = draw_texture_again(tex, im.rgba, im.w, im.h), free(im.rgba);
        free(f);
    }
    if (tex < 0)
        return;
    box(x - 3, y - 3, wide + 6, high + 6, -1, cyan[0], cyan[1], cyan[2], 0.8f);
    box(x, y, wide, high, -1, 0, 0, 0, 1);
    box4(x, y, wide, high, cut, tex, full, full);
    box(x - 3, y + high + 3, wide + 6, 52, -1, 0.03f, 0.05f, 0.1f, 0.85f);
    driver_name(d, s, sizeof s);
    size = text_width(&g_text, s, 24) > wide - 10 ? 24 * (wide - 10) / text_width(&g_text, s, 24) : 24;
    text_at(&g_text, x + 5, y + high + 5, size, s, white, 1);
    career_about(d, "Nationalit\xe4t", a, sizeof a), career_about(d, "Alter", b, sizeof b);
    snprintf(s, sizeof s, "%s, %s", a, b);
    size = text_width(&g_text, s, 19) > wide - 10 ? 19 * (wide - 10) / text_width(&g_text, s, 19) : 19;
    text_at(&g_text, x + 5, y + high + 31, size, s, grey, 1);
}

static int arms_icon(int item)                           /* the symbol of ZSAbstimmung: Tuningteile IconINDEX in Abstimm\ZS_Ikons, pure blue see-through; -1 none */
{
    static int tex[22], done[22];
    char s[8], name[16], path[48];
    if (item < 0 || item >= 22)
        return -1;
    if (!done[item]) {
        size_t n, i;
        uint8_t *f;
        n2d_image im;
        done[item] = 1, tex[item] = -1;
        snprintf(s, sizeof s, "%d", item);
        table_text("Tuningteile", table_find("Tuningteile", "NummerdesTuningteils", s), "IconINDEX", name, sizeof name);
        snprintf(path, sizeof path, "Abstimm\\ZS_Ikons\\%s.tga", name);
        if (name[0] && (f = n2d_load(path, &n)) != NULL) {
            if (n2d_tga(f, n, &im)) {
                for (i = 0; i < (size_t)im.w * im.h; i++)
                    if (im.rgba[4 * i] < 24 && im.rgba[4 * i + 1] < 24 && im.rgba[4 * i + 2] > 230)
                        im.rgba[4 * i + 3] = 0;
                tex[item] = draw_texture_again(-1, im.rgba, im.w, im.h), free(im.rgba);
            }
            free(f);
        }
    }
    return tex[item];
}

static void arms_panel(void)                             /* own form of ZSABSTIMMUNG: the three sets as rows of symbols, the store below */
{
    static const float all[4] = {0, 0, 1, 1}, full[4] = {1, 1, 1, 1}, dim[4] = {0.45f, 0.45f, 0.45f, 1};
    const float iw = 44, ih = 30, gap = 4, wide = 8 * (iw + gap) + 12, x = g_wide - wide - 14 - (g_wide - 960) * 0.25f;
    float y = 122;
    int s, k, n = 0, place = g_row[g_at].go >= DO_SLOT && g_row[g_at].go < DO_SLOT + 8 ? g_row[g_at].go - DO_SLOT : -1;
    char t[48];
    for (s = 0; s < 3; s++, y += ih + 34) {
        const float *c = s == g_car_game.active ? orange : s == g_edit_set ? cyan : white;
        snprintf(t, sizeof t, s == g_car_game.active ? T("Set %d - for the races", "Set %d - f\xfcr die Rennen") : "Set %d", s + 1);
        text_at(&g_text, x, y, 19, t, c, 1);
        box(x - 3, y + 22, wide, ih + 10, -1, 0.03f, 0.05f, 0.1f, 0.85f);
        for (k = 0; k < 8; k++) {
            float px = x + 3 + k * (iw + gap), py = y + 27;
            int it = g_car_game.set[s][k], tx = it ? arms_icon(it - 1) : -1;
            if (s == g_edit_set && k == place)
                box(px - 2, py - 2, iw + 4, ih + 4, -1, c[0], c[1], c[2], 0.9f);
            box(px, py, iw, ih, -1, 0.12f, 0.13f, 0.16f, 1);
            if (tx >= 0)
                box4(px, py, iw, ih, all, tx, s == g_car_game.active || s == g_edit_set ? full : dim, s == g_car_game.active || s == g_edit_set ? full : dim);
        }
    }
    text_at(&g_text, x, y, 19, T("Store", "Vorrat"), white, 1);
    for (k = 0; k < 22; k++)
        if (g_car_game.item[k] && arms_icon(k) >= 0) {
            float px = x + 3 + (n % 8) * (iw + gap), py = y + 27 + (n / 8) * (ih + gap);
            box(px, py, iw, ih, -1, 0.12f, 0.13f, 0.16f, 1);
            box4(px, py, iw, ih, all, arms_icon(k), full, full);
            n++;
        }
}

static void pick_panel(void)                             /* the eight chosen as symbols */
{
    static const float all[4] = {0, 0, 1, 1}, full[4] = {1, 1, 1, 1};
    const float iw = 44, ih = 30, gap = 4, wide = 8 * (iw + gap) + 12, x = g_wide - wide - 14 - (g_wide - 960) * 0.25f, y = 122;
    int k, tx;
    box(x - 3, y + 22, wide, ih + 10, -1, 0.03f, 0.05f, 0.1f, 0.85f);
    for (k = 0; k < 8; k++) {
        float px = x + 3 + k * (iw + gap), py = y + 27;
        if (g_at == k)
            box(px - 2, py - 2, iw + 4, ih + 4, -1, cyan[0], cyan[1], cyan[2], 0.9f);
        box(px, py, iw, ih, -1, 0.12f, 0.13f, 0.16f, 1);
        if (g_set.arms[k] && (tx = arms_icon(g_set.arms[k] - 1)) >= 0)
            box4(px, py, iw, ih, all, tx, full, full);
    }
}

static void card(void)                                   /* the car's values of AutoDB as bars, right of the list */
{
    const char *car = g_cars[g_set.car].dir;
    static n2d_car own;                                  /* a car AutoDB does not know: N.I.C.E. 1's, the demo's: out of its file */
    int at = table_find("AutoDB", "InternerAutoname", car), i;
    float W = g_wide - 24 - (ROW_W + 20), x, y = 62, bar_x, bar_w;
    char t[64], made[48], year[16], drive[24], a[40];
    double v[5], full[5];
    const char *label[5];
    char shown[5][24];
    if (W < 290)
        return;
    if (at >= 0 && table_number("AutoDB", at, "Leistung") <= 0)
        at = -1;
    if (at < 0 && ((_stricmp(own.dir, car) && !n2d_car_load(car, &own)) || own.hp <= 0))
        return;
    W = W > 400 ? 400 : W, x = g_wide - 24 - W, bar_x = x + 138, bar_w = W - 138 - 92;
    v[0] = at < 0 ? own.hp : table_number("AutoDB", at, "Leistung"), full[0] = 1000, label[0] = T("Power", "Leistung");
    snprintf(shown[0], 24, T("%.0f hp", "%.0f PS"), v[0]);
    v[1] = at < 0 ? own.top : table_number("AutoDB", at, "TopSpeed"), full[1] = 400, label[1] = T("Top speed", "Spitze");
    snprintf(shown[1], 24, g_set.mph ? "%.0f mph" : "%.0f km/h", v[1] * (g_set.mph ? 0.6214 : 1));
    v[2] = at < 0 ? own.mass / own.hp < 8 ? 1.92 * pow(own.mass / own.hp, 0.75) : 9.1 + 2 * (own.mass / own.hp - 8)     /* fitted to AutoDB's cars */
         : table_number("AutoDB", at, "Beschleunigungvon0-100"), label[2] = g_set.mph ? "0 - 62 mph" : "0 - 100 km/h";
    snprintf(shown[2], 24, v[2] < 10 ? "%.1f s" : "%.0f s", v[2]);
    if (g_set.german && strchr(shown[2], '.'))
        *strchr(shown[2], '.') = ',';
    v[2] = v[2] > 0 ? 2 / v[2] : 0, full[2] = 1;          /* the shorter the time, the longer the bar */
    v[3] = at < 0 ? own.brake : table_number("AutoDB", at, "BremsenGrip(m/s)"), full[3] = 40, label[3] = T("Brakes", "Bremsen");
    snprintf(shown[3], 24, "%.0f", v[3]);                   /* the font has no square sign */
    v[4] = at < 0 ? own.grip : table_number("AutoDB", at, "Haftung"), full[4] = 70, label[4] = T("Grip", "Haftung");
    snprintf(shown[4], 24, "%.0f", v[4]);
    box(x, y, W, 290, -1, 0.03f, 0.05f, 0.1f, 0.82f);
    box(x, y, W, 5, -1, cyan[0], cyan[1], cyan[2], 0.9f);
    snprintf(t, sizeof t, "%s", g_set.old && old_ok(g_set.car) ? g_cars[g_set.car].old_title : g_cars[g_set.car].title);
    text_at(&g_text, x + 12, y + 12, text_width(&g_text, t, 27) > W - 24 ? 27 * (W - 24) / text_width(&g_text, t, 27) : 27, t, white, 1);
    made[0] = year[0] = drive[0] = 0;
    if (at >= 0)
        table_text("AutoDB", at, "Hersteller", made, sizeof made), table_text("AutoDB", at, "Baujahr", year, sizeof year);
    snprintf(t, sizeof t, made[0] && year[0] ? "%s, %s" : "%s%s", made, year);
    text_at(&g_text, x + 12, y + 44, text_width(&g_text, t, 19) > W - 24 ? 19 * (W - 24) / text_width(&g_text, t, 19) : 19, t, grey, 1);
    for (i = 0; i < 5; i++) {
        float r = y + 80 + 34.0f * i, f = (float)(v[i] / full[i]);
        f = f > 1 ? 1 : f < 0.02f ? 0.02f : f;
        text_at(&g_text, x + 12, r, 20, label[i], grey, 1);
        box(bar_x, r + 3, bar_w, 16, -1, 1, 1, 1, 0.12f);
        box(bar_x, r + 3, bar_w * f, 16, -1, orange[0], orange[1], orange[2], 0.9f);
        text_at(&g_text, x + W - 12 - text_width(&g_text, shown[i], 20), r, 20, shown[i], white, 1);
    }
    if (at >= 0)
        table_text("AutoDB", at, "Antriebsart", drive, sizeof drive);
    snprintf(a, sizeof a, "%s", !_stricmp(drive, "Allrad") ? T("all-wheel drive", "Allradantrieb") : !_stricmp(drive, "Front") ? T("front drive", "Frontantrieb")
             : !_stricmp(drive, "Heck") ? T("rear drive", "Heckantrieb") : "");
    snprintf(t, sizeof t, T("%d kg    %s    %d gears", "%d kg    %s    %d G\xe4nge"), at < 0 ? (int)own.mass : career_fact(car, "AutoGewicht"), a, at < 0 ? own.gears : career_fact(car, "AnzahlGaenge"));
    text_at(&g_text, x + 12, y + 254, text_width(&g_text, t, 19) > W - 24 ? 19 * (W - 24) / text_width(&g_text, t, 19) : 19, t, grey, 1);
}

static void course(void)                                 /* the standing after each race of the season, as the original's SAISONVERLAUF */
{
    const career_class *c = &g_car_game.c[g_class];
    const career_race_done *r = c->nnow ? c->now : c->before;
    int n = c->nnow ? c->nnow : c->nbefore, races = career_races(c), i, k;
    float W = g_wide - 24 - (ROW_W + 20), x, y = 62, gx, gy, gw, gh = 196;
    char t[64];
    if (W < 290 || !n)
        return;
    W = W > 440 ? 440 : W, x = g_wide - 24 - W, gx = x + 44, gy = y + 56, gw = W - 44 - 20;
    races = races > n ? races : n;
    box(x, y, W, 310, -1, 0.03f, 0.05f, 0.1f, 0.82f);
    box(x, y, W, 5, -1, cyan[0], cyan[1], cyan[2], 0.9f);
    snprintf(t, sizeof t, "%s  %s", c->nnow ? T("This season", "Diese Saison") : T("Season before", "Saison davor"), class_name(g_class));
    text_at(&g_text, x + 12, y + 14, 24, t, white, 1);
    for (k = 1; k <= 8; k++) {                           /* a line for each place, 1 on top */
        float ly = gy + gh * (k - 1) / 7.0f;
        box(gx, ly, gw, 1, -1, 1, 1, 1, k == 3 ? 0.35f : 0.12f);           /* places 1 to 3 go up */
        snprintf(t, sizeof t, "%d", k);
        text_at(&g_text, x + 14, ly - 10, 18, t, grey, 1);
    }
    for (i = 0; i < n; i++) {
        float px = gx + (races > 1 ? gw * i / (races - 1.0f) : gw / 2), py = gy + gh * (r[i].standing - 1) / 7.0f;
        if (i) {                                         /* the line from the race before, in small steps */
            float qx = gx + gw * (i - 1) / (races - 1.0f), qy = gy + gh * (r[i - 1].standing - 1) / 7.0f;
            for (k = 0; k <= 24; k++)
                box(qx + (px - qx) * k / 24 - 2, qy + (py - qy) * k / 24 - 2, 4, 4, -1, orange[0], orange[1], orange[2], 0.8f);
        }
        box(px - 6, py - 6, 12, 12, -1, r[i].place == 1 ? 1.0f : r[i].place < 0 ? 0.8f : cyan[0], r[i].place == 1 ? 0.85f : r[i].place < 0 ? 0.2f : cyan[1],
            r[i].place == 1 ? 0.2f : r[i].place < 0 ? 0.2f : cyan[2], 1);
    }
    snprintf(t, sizeof t, T("race 1 to %d;  yellow: won, red: out", "Rennen 1 bis %d;  gelb: gewonnen, rot: raus"), races);
    text_at(&g_text, x + 12, y + 284, 17, t, grey, 1);
}

static int g_track_map = -1;                            /* picture of the road of the track behind the menu */
void menu_track_map(int tex) { g_track_map = tex; }

static void lobby_map(void)                              /* the host's track as a map, right of the list, where else the car stands */
{
    const float size = 360;
    float W = g_wide - 24 - (ROW_W + 20), x, y = 150, s = 24, tw;
    const char *t = g_lan.host ? g_levels[g_set.track].title : lan_track(g_lan.choice.dir, g_lan.choice.level);
    if (!t || W < size)
        return;
    W = W > 400 ? 400 : W, x = g_wide - 24 - W;
    box(x, y, W, size + 60, -1, 0.03f, 0.05f, 0.1f, 0.82f);
    box(x, y, W, 5, -1, cyan[0], cyan[1], cyan[2], 0.9f);
    tw = text_width(&g_text, t, s);
    s = tw > W - 24 ? s * (W - 24) / tw : s;
    text_at(&g_text, x + 12, y + 12, s, t, white, 1);
    box(x + (W - size) / 2, y + 50, size, size, g_track_map, 1, 1, 1, 1);
}

void menu_draw(int w, int h)
{
    static const float dark[4] = {0, 0, 0.02f, 0.80f}, clear[4] = {0, 0, 0.02f, 0};
    const char *hint = T("Arrows: choose and change    Enter: select    Esc: back", "Pfeile: w\xe4hlen und \xe4ndern    Enter: ausw\xe4hlen    Esc: zur\xfc" "ck");
    int i;
    build();
    measure(w, h);
    if (g_screen == SCREEN_LAN || (g_screen == SCREEN_LOBBY && !menu_shows_car())) {       /* the original's pictures, cut to the window */
        static const char *const file[2] = {"Arcade\\Backs\\Netzwerk.tga", "Arcade\\Backs\\netwait.tga"};
        static const float full[4] = {1, 1, 1, 1};
        static int tex[2] = {-2, -2};
        int k = g_screen == SCREEN_LOBBY;
        float cut = (1 - 0.94f * 4 / 3 * 720 / g_wide * 0.94f) / 2, uv[4] = {0.03f, 0, 0.97f, 1};
        cut = cut < 0 ? 0 : cut, uv[1] = cut * 0.6f, uv[3] = 1 - cut * 1.4f;
        if (tex[k] == -2)
            tex[k] = picture(file[k]);
        if (tex[k] >= 0)
            box4(0, 0, g_wide, 720, uv, tex[k], full, full);
    }
    box4(0, 0, 900, 720, NULL, -1, dark, clear);
    box(0, 50, 620, 61, g_big, 1, 1, 1, 1);
    text_at(&g_title, 48, 56, 46, title_of(g_screen), cyan, 1);
    for (i = g_pin ? 0 : g_top; i < g_top + g_pin + ROWS && i < g_nrow; i = i || !g_pin ? i + 1 : g_top + 1) {
        const row *r = &g_row[i];
        int big = g_pin && !i;
        float y = big ? row_y + 3 : LIST_Y + (i - g_pin - g_top) * row_h, size = big ? 33.0f : 29.0f, room = ROW_W - 70;
        const float *c = r->kind == ROW_OFF ? grey : i == g_at || (r->kind == ROW_INFO && r->does) ? orange : white;
        float dim = r->kind == ROW_OFF ? 0.45f : i == g_at ? 1.25f : 0.8f;
        if (big)
            box(0, row_y, ROW_W, row_h + 6, g_bar[0], 0.35f * dim, 1.15f * dim, 0.35f * dim, 1);
        else
            box(0, y, r->kind == ROW_VALUE || r->kind == ROW_INFO || r->kind == ROW_TEXT || r->shown[0] || g_screen == SCREEN_REPLAYS ? ROW_W : 440, row_h - 4, g_bar[i % 5], dim, dim, dim, r->kind == ROW_OFF ? 0.6f : 0.95f);
        if (text_width(&g_text, r->label, size) > room)
            size *= room / text_width(&g_text, r->label, size);
        text_at(&g_text, 48, y + (row_h - 10 - size) / 2, size, r->label, c, 1);
        if ((r->kind == ROW_INFO || r->kind == ROW_TEXT || r->kind == ROW_GO) && r->shown[0] && g_screen != SCREEN_REPLAYS) {
            float s = 25, most = ROW_W - VALUE_X - 20, tw = text_width(&g_text, r->shown, s);
            text_at(&g_text, VALUE_X, y + 4, tw > most ? s * most / tw : s, r->shown, c, 1);
        }
        if (r->kind == ROW_VALUE) {
            float s = 29, most = ROW_W - VALUE_X - 100, tw = text_width(&g_text, r->shown, s);
            if (tw > most)
                s *= most / tw;
            text_at(&g_text, VALUE_X, y + 2, 29, "<", i == g_at ? orange : grey, can_go(r, -1) ? 1.0f : 0.35f);
            text_at(&g_text, VALUE_X + 30, y + (row_h - 10 - s) / 2, s, r->shown, c, 1);
            text_at(&g_text, ROW_W - 62, y + 2, 29, ">", i == g_at ? orange : grey, can_go(r, 1) ? 1.0f : 0.35f);
        }
    }
    if (g_screen == SCREEN_LADDER)
        ladder();
    if (g_screen == SCREEN_STATS)
        course();
    if (menu_shows_car() && g_screen != SCREEN_SHOP && g_ncars)
        card();
    if (g_screen == SCREEN_LOBBY && g_track_map >= 0 && !menu_shows_car())
        lobby_map();
    if (g_screen == SCREEN_ARMS && g_car_game.on)
        arms_panel();
    if (g_screen == SCREEN_PICK)
        pick_panel();
    if (g_screen == SCREEN_CARNEW)
        figure(g_new_driver);
    if (g_screen == SCREEN_CAREER && !menu_shows_car())
        figure(g_car_game.driver);
    if (g_screen == SCREEN_SEASON)
        figure(g_row[g_at].go == DO_TALK && g_row[g_at].kind == ROW_GO ? g_talk[g_at] : g_car_game.driver);
    if (g_nrow - g_pin > ROWS) {
        float all = ROWS * row_h - 4, n = (float)(g_nrow - g_pin);
        box(ROW_W + 6, LIST_Y, 5, all, -1, 1, 1, 1, 0.2f);
        box(ROW_W + 6, LIST_Y + all * g_top / n, 5, all * ROWS / n, -1, orange[0], orange[1], orange[2], 0.9f);
    }
    if (g_row[g_at].help)
        text_at(&g_text, 48, 640, 24, g_row[g_at].help, white, 0.95f);
    text_at(&g_text, 48, 675, 20, hint, grey, 1);
}

void menu_hud(int w, int h, const char *s)
{
    measure(w, h);
    text_at(&g_text, g_wide - text_width(&g_text, s, 22) - 12, 8, 22, s, white, 0.9f);
}

void menu_picture(int w, int h, float y, float bw, float bh, int tex, float a)   /* centred, in the 720 units high */
{
    static const float uv[4] = {0, 0, 1, 1};
    float c[4] = {1, 1, 1, 1};
    c[3] = a;
    measure(w, h);
    box4((g_wide - bw) / 2, y, bw, bh, uv, tex, c, c);
}

#ifdef N2_MOVIE
/* for the film mode beside the game (movie/movie.c): window size w x h, places in 720 high units, x 0 .. menu_movie_wide */
float menu_movie_wide(int w, int h) { measure(w, h); return g_wide; }
float menu_movie_text(int w, int h, float x, float y, float size, int align, int title, const char *s, const float *rgb, float a)
{
    const face *f = title ? &g_title : &g_text;
    float tw;
    measure(w, h);
    tw = text_width(f, s, size);
    text_at(f, x - (align == 1 ? tw / 2 : align == 2 ? tw : 0), y, size, s, rgb, a);
    return tw;
}
void menu_movie_box(int w, int h, float x, float y, float bw, float bh, int tex, const float uv[4], const float rgba[4])
{
    measure(w, h);
    box4(x, y, bw, bh, uv, tex, rgba, rgba);
}
#endif

static void centered(const face *f, float y, float size, const char *s, const float *rgb)
{
    text_at(f, (g_wide - text_width(f, s, size)) / 2, y, size, s, rgb, 1);
}

/* ---- the original's dials (0x40d5f0..0x40d798): revs, gear, speed, heat of the engine, made of Display.TGA.
 * Places from the lower right corner in its 640 x 480 ---- */
#define DIAL 1.7f
static void part_at(float x, float y, int sx, int sy, int w, int h, int tex, const float *c)
{
    const float uv[4] = {(sx + 0.5f) / 256, (sy + 0.5f) / 256, (sx + w - 0.5f) / 256, (sy + h - 0.5f) / 256}, rgba[4] = {c[0], c[1], c[2], 1};
    box4(g_wide + DIAL * x, 720 + DIAL * y, DIAL * w, DIAL * h, uv, tex, rgba, rgba);
}

static void needle(float x, float y, float size, float turn, int tex)     /* 0x40f8d0: turn 0 points down, clockwise */
{
    static const float at[4][4] = {{-5, -6, 148, 190}, {5, -6, 157, 190}, {5, 42, 157, 236}, {-5, 42, 148, 236}};      /* 0x46bf88 */
    static const int corner[6] = {0, 1, 2, 0, 2, 3};
    draw_vertex v[6];
    int i;
    memset(v, 0, sizeof v);
    for (i = 0; i < 6; i++) {
        const float *a = at[corner[i]];
        float px = x + size * (a[0] * cosf(turn) - a[1] * sinf(turn)), py = y + size * (a[0] * sinf(turn) + a[1] * cosf(turn));
        v[i].pos[0] = (g_wide + DIAL * px) * 2 / g_wide - 1, v[i].pos[1] = -1 - DIAL * py / 360;
        v[i].uv[0] = (a[2] + 0.5f) / 256, v[i].uv[1] = (a[3] + 0.5f) / 256;
        v[i].color[0] = v[i].color[1] = v[i].color[2] = v[i].a = 1;
    }
    draw_ui(v, 6, tex);
}

static void dials(const menu_dash *d, float revs)
{
    static const float full[3] = {1, 1, 1};
    const char *unit = g_set.mph ? "MPH" : "KM/H";
    int v = (int)(d->speed * (g_set.mph ? 0.6214f : 1)), k;
    part_at(-113, -89, 171, 171, 85, 85, d->parts, full);
    text_at(&g_text, g_wide - DIAL * 67, 720 - DIAL * 30, DIAL * 10, unit, grey, 1);
    text_at(&g_text, g_wide - DIAL * 6 - text_width(&g_text, T("GEAR", "GANG"), DIAL * 10), 720 - DIAL * 48, DIAL * 10, T("GEAR", "GANG"), grey, 1);
    needle(-71, -54, 0.4f, 3.14159f + 0.9f * (d->temp > 1.5f ? 1.5f : d->temp) - 0.3f, d->parts);
    needle(-70, -46, 1, revs * 6.28319f * 0.7f, d->parts);
    part_at(-27, -35, d->gear > 0 ? 24 * d->gear : d->gear ? 24 : 0, d->gear > 0 ? 0 : 15, 24, 14, d->parts, full);
    for (k = 2; k >= 0; k--, v /= 10)
        part_at(-67 + 20.0f * k, -18, 24 * (v % 10), 0, 21, 14, d->parts, full);
}

void menu_race(int w, int h, const menu_dash *d)
{
    static const float hot_red[3] = {1, 0.3f, 0.2f};
    char a[24], s[64];
    float y = 12, part = d->rpm < 0 ? 0 : d->rpm > 1 ? 1 : d->rpm;
    measure(w, h);
    g_edge = 1;                                          /* no boxes behind the displays, as in the original */
    if (d->alive)
        snprintf(s, sizeof s, T("%d of %d left", "Noch %d von %d"), d->alive, d->cars);
    else
        snprintf(s, sizeof s, g_event == 7 ? T("Test drive", "Probefahrt") : d->event == 1 ? "Training" : d->event ? T("Time attack", "Zeitfahren") : T("Place %d / %d", "Platz %d / %d"), d->place, d->cars);
    text_at(&g_text, 22, y, 34, s, orange, 1), y += 34;
    snprintf(s, sizeof s, d->event == 1 || d->alive ? T("Lap %d", "Runde %d") : T("Lap %d / %d", "Runde %d / %d"), d->lap < 1 ? 1 : d->lap > d->laps && d->event != 1 && !d->alive ? d->laps : d->lap, d->laps);
    text_at(&g_text, 22, y, 26, s, white, 1), y += 27;
    text_at(&g_text, 22, y, 26, clock_text(a, d->time), white, 1);
    if (d->against) {                                    /* green: in front of the ghost */
        static const float good[3] = {0.35f, 1, 0.35f}, bad[3] = {1, 0.4f, 0.3f};
        snprintf(s, sizeof s, "%+.2f", d->delta);
        text_at(&g_text, 160, y, 26, s, d->delta <= 0 ? good : bad, 1);
    }
    y += 30;
    if (d->last > 0) {
        snprintf(s, sizeof s, T("Last   %s", "Letzte   %s"), clock_text(a, d->last));
        text_at(&g_text, 22, y, 21, s, white, 1), y += 23;
        snprintf(s, sizeof s, T("Best   %s", "Beste   %s"), clock_text(a, d->best));
        text_at(&g_text, 22, y, 21, s, cyan, 1), y += 23;
    }
    if (d->record > 0) {
        snprintf(s, sizeof s, T("Record   %s", "Rekord   %s"), clock_text(a, d->record));
        text_at(&g_text, 22, y, 21, s, grey, 1);
    }
    dials(d, part);
    if (d->heat >= 0) {                                  /* the booster heats the engine */
        float hot = d->heat > 1 ? 1 : d->heat;
        int much = hot > 0.8f;                           /* from here on it damages the engine */
        text_at(&g_text, g_wide - 202, 512, 25, "Nitro", much ? hot_red : d->nitro ? orange : white, 1);
        if (much)
            text_at(&g_text, g_wide - 138, 517, 17, T("engine too hot!", "Motor zu hei\xdf!"), hot_red, 1);
        box(g_wide - 202, 544, 180, 8, -1, 0.3f, 0.3f, 0.3f, 0.8f);
        box(g_wide - 202, 544, 180 * hot, 8, -1, much ? 1.0f : 0.2f + hot, much ? 0.1f : 0.6f, much ? 0.1f : 1 - hot, 1);
    }
    if (d->alive && d->wait > 0 && d->left <= 0) {
        snprintf(s, sizeof s, T("Weapons in %d s", "Waffen frei in %d s"), (int)ceilf(d->wait));
        centered(&g_text, 276, 30, s, orange);
    }
    if (d->hunt && d->left <= 0) {                       /* in the original only a number at the left */
        static const float good[3] = {0.35f, 1, 0.35f};
        s[0] = 0;
        if (d->lost > 0)
            snprintf(s, sizeof s, d->hunt == 1 ? T("Back to the front!  Caught in %d s", "Zur\xfc" "ck an die Spitze!  Gefangen in %d s") : T("The fox has lost the lead!  %d s to go", "Der Fuchs ist nicht mehr vorne!  Noch %d s"), (int)ceilf(30 - d->lost));
        else if (d->wait > 0)
            snprintf(s, sizeof s, d->hunt == 1 ? T("The hunters start in %d s", "Die J\xe4ger starten in %d s") : T("The fox is on the run.  You start in %d s", "Der Fuchs ist los.  Du startest in %d s"), (int)ceilf(d->wait));
        centered(&g_text, 276, 30, s, d->lost > 0 ? d->hunt == 1 ? hot_red : good : orange);
    }
    if (d->left > 0 && d->left <= 3) {
        snprintf(s, sizeof s, "%d", (int)ceilf(d->left));
        centered(&g_title, 170, 150, s, orange);
    } else if (d->message && d->message[0])
        centered(&g_title, 222, 44, d->message, orange);  /* below mirror and arrow */
    g_edge = 0;
}

/* the displays around the picture; places and sizes of the original's 640 x 480, times 1.5 */
void menu_map(int w, int h, int tex, const menu_dot *dot, int n)     /* 0x40d16f */
{
    static const float color[4][3] = {{0, 1, 0}, {0.6f, 0.6f, 0.6f}, {1, 0.1f, 0.05f}, {1, 0.6f, 0}};
    static const int order[4] = {1, 0, 3, 2};            /* who is out, the others, the fox, own car on top */
    const float size = 192, y = 48, r = 5.5f;
    float x;
    int i, k;
    measure(w, h);
    x = g_wide - 198;
    box(x, y, size, size, tex, 1, 1, 1, 0.9f);
    for (k = 0; k < 4; k++)
        for (i = 0; i < n; i++)
            if (dot[i].kind == order[k]) {
                const float *c = color[dot[i].kind];
                float cx = x + dot[i].x * size, cy = y + dot[i].y * size;
                box(cx - r - 1, cy - r - 1, 2 * r + 2, 2 * r + 2, g_disc, 0, 0, 0, 0.8f);
                box(cx - r, cy - r, 2 * r, 2 * r, g_disc, c[0], c[1], c[2], 1);
            }
}

#define MIRROR_W 229.5f
#define MIRROR_H 87.0f
void menu_mirror_size(int w, int h, int *mw, int *mh)
{
    measure(w, h);
    *mw = (int)(MIRROR_W * g_px + 0.5f), *mh = (int)(MIRROR_H * g_px + 0.5f);
}

void menu_mirror(int w, int h, int frame)                /* 0x40df27 */
{
    static const float turned[4] = {1, 0, 0, 1}, full[4] = {1, 1, 1, 1};
    static const float part[4][8] = {                    /* x, y, w, h on the screen; x, y, w, h in the picture */
        {-7, -5, 7, 68, 0, 188, 7, 68}, {153, -5, 7, 68, 8, 188, 7, 68}, {0, -9, 153, 9, 17, 239, 153, 9}, {0, 58, 153, 6, 17, 249, 153, 6}};
    float x, y = 13.5f;
    int i;
    measure(w, h);
    x = (g_wide - MIRROR_W) / 2;
    box4(x, y, MIRROR_W, MIRROR_H, turned, DRAW_MIRROR, full, full);
    for (i = 0; i < 4 && frame >= 0; i++) {
        const float *p = part[i];
        float uv[4] = {(p[4] + 0.5f) / 256, (p[5] + 0.5f) / 256, (p[4] + p[6] - 0.5f) / 256, (p[5] + p[7] - 0.5f) / 256};
        box4(x + 1.5f * p[0], y + 1.5f * p[1], 1.5f * p[2], 1.5f * p[3], uv, frame, full, full);
    }
}

void menu_name(int w, int h, float x, float y, const char *name, float a)    /* 0x4104d0 */
{
    const float size = 21;
    float wide, left, top;
    measure(w, h);
    wide = text_width(&g_text, name, size);
    left = (x + 1) * g_wide / 2 - wide / 2, top = (1 - y) * 360 - 30;
    if (left > 0 && left + wide < g_wide && top > 0 && top < 700)
        text_at(&g_text, left, top, size, name, cyan, a);
}

void menu_arrow(int w, int h, int tex, int sign, float over, float a)        /* 0x40d356 */
{
    int i = abs(sign) - 1;
    float u = (float)(i >> 2) / 2, v = (i & 3) * 60 / 256.0f, e = 0.5f / 256;
    float red = (over + 10) / 10, green = (10 - over) / 10, c[4], uv[4];
    if (i < 0 || i > 7 || tex < 0)
        return;
    measure(w, h);
    uv[0] = u + e, uv[1] = v + e, uv[2] = u + 0.5f - e, uv[3] = v + 60 / 256.0f - e;
    if (sign < 0)
        uv[0] = u + 0.5f - e, uv[2] = u + e;
    c[0] = red < 0 ? 0 : red > 1 ? 1 : red, c[1] = green < 0 ? 0 : green > 1 ? 1 : green, c[2] = 0, c[3] = a;
    box4(g_wide / 2 - 96, 120, 192, 90, uv, tex, c, c);
}

/* the chosen weapon with its supply, and two others at work: 0x40d497; pictures: 4 x 4, 64 x 48 each */
void menu_weapon(int w, int h, const int slot[3], float left, int active, int icons, int parts)
{
    static const char *const name[23][2] = {{"Gatling gun", "Gatling"}, {"Oil", "\xd6lwerfer"}, {"Nails", "Nagelwerfer"}, {"Nail gun", "Nagelkanone"},
        {"Slicer", "Schlitzer"}, {"Mines", "Minen"}, {"Homing missile", "Suchrakete"}, {"EMP missile", "EMP-Rakete"}, {"Grenades", "Granaten"},
        {"Repair", "Reparatur"}, {"Carrera", "Carrera"}, {"Ground effect", "Bodensauger"}, {"ACDC", "ACDC"}, {"Marionator", "Marionator"},
        {"Remote", "Remote"}, {"Bungee", "Bungee"}, {"Power steering", "Servolenkung"}, {"Motor manager", "Motormanager"}, {"Brake assistant", "Bremsassistent"},
        {"Turbotron", "Turbotron"}, {"Missile control", "Raketenleitung"}, {"Dark night", "Dark Night"}, {"Ball bearings", "Kugellager"}};
    static const float place[3][4] = {{-130, 616, 96, 72}, {-222, 638, 80, 60}, {-306, 638, 80, 60}};      /* from the right edge of the box */
    const float full[4] = {1, 1, 1, 1}, part = left < 0 ? 0 : left > 1 ? 1 : left;
    float x, r;
    int i;
    measure(w, h);
    r = g_wide - 264;                                    /* left of the speed */
    for (i = 0; i < 3; i++) {
        int c = slot[i] == 22 ? 2 : slot[i] > 14 ? slot[i] == 20 ? 15 : 13 : slot[i];      /* 22: N1's ball bearings, the nails' picture */
        float uv[4] = {((c & 3) * 64 + 0.5f) / 256, ((c >> 2) * 48 + 0.5f) / 256, ((c & 3) * 64 + 63.5f) / 256, ((c >> 2) * 48 + 47.5f) / 256};
        if (slot[i] >= 0)
            box4(r + place[i][0], place[i][1], place[i][2], place[i][3], uv, icons, full, full);
    }
    if (slot[0] < 0)
        return;
    {
        float uv[4] = {49.5f / 256, 103.5f / 256, 58.5f / 256, (103.5f + 47 * part) / 256};
        box(r - 20, 616, 12, 72, -1, 0.3f, 0.3f, 0.3f, 0.6f);
        if (part > 0)
            box4(r - 20, 616 + 72 * (1 - part), 12, 72 * part, uv, parts, full, full);
    }
    x = text_width(&g_text, name[slot[0]][g_set.german != 0], 19);
    g_edge = 1;
    text_at(&g_text, r - 69 - x / 2, 687, 19, name[slot[0]][g_set.german != 0], active ? orange : white, 1);
    g_edge = 0;
}

void menu_cross(int w, int h, float x, float y, int locked, int parts)       /* 0x40d451, 0x40fdf0 */
{
    static const float uv[4] = {0.25f / 256, 65.25f / 256, 18.75f / 256, 83.75f / 256};
    const float color[4] = {1, locked ? 0.15f : 1, locked ? 0.1f : 1, 1};
    measure(w, h);
    box4((x + 1) / 2 * g_wide - 16, (1 - y) * 360 - 16, 32, 32, uv, parts, color, color);
}

/* the car seen from above, part by part, 0x40f030 and its table 0x46be48: width, height, x, y (from 84 above the lower
 * edge), place in the picture, which damage, picture. flat: 1 = left tyres, 2 = right; nails and shots burst them without
 * damage, and the original then shows nothing here. The car looks at us: its left side is on the right */
void menu_damage(int w, int h, int body, int parts, const float *damage, int flat, float now)
{
    enum { ENGINE, TYRES, BRAKES, CHASSIS = 4, SHOCKS = 7, GEARBOX };
    static const short part[17][8] = {
        {52, 52, 56, 12, 58, 5, ENGINE, 0}, {46, 17, 93, 21, 205, 170, GEARBOX, 0}, {23, 13, 58, 57, 115, 76, GEARBOX, 1},
        {6, 11, 86, 16, 99, 76, SHOCKS, 1}, {10, 15, 130, 18, 79, 73, SHOCKS, 1}, {14, 25, 96, 33, 53, 68, SHOCKS, 1},
        {11, 21, 30, 28, 35, 70, SHOCKS, 1}, {30, 43, 116, 41, 93, 82, TYRES, 0}, {16, 26, 144, 22, 233, 134, TYRES, 0},
        {32, 34, 0, 30, 57, 63, TYRES, 0}, {16, 16, 128, 25, 215, 75, BRAKES, 1}, {26, 24, 92, 47, 176, 71, BRAKES, 1},
        {16, 21, 19, 38, 148, 73, BRAKES, 1}, {78, 30, 71, 0, 148, 132, CHASSIS, 0}, {28, 27, 107, 21, 55, 98, CHASSIS, 0},
        {64, 65, 7, 11, 56, 184, CHASSIS, 0}, {44, 18, 65, 60, 151, 163, CHASSIS, 0}};
    int i;
    measure(w, h);
    for (i = 0; i < 17; i++) {
        const short *p = part[i];
        const float e = 0.25f / 256;
        int burst = p[6] == TYRES && flat & (p[2] > 56 ? 1 : 2);
        float d = burst ? 1 : damage[p[6]], k = (d - 0.5f) / 0.4f, c[4] = {1, 1, 1, 1};
        float uv[4] = {p[4] / 256.0f + e, p[5] / 256.0f + e, (p[4] + p[0]) / 256.0f - e, (p[5] + p[1]) / 256.0f - e};
        if (d > 0.5f && !(d >= 0.9f && now - floorf(now) < 0.5f))            /* from 90 % on it flashes */
            c[1] = c[2] = k > 1 ? 0 : 1 - k;
        box4(1.5f * (p[2] + 5), 594 + 1.5f * (p[3] - 1), 1.5f * p[0], 1.5f * p[1], uv, p[7] ? parts : body, c, c);
    }
}

static int make_disc(void)
{
    static uint8_t p[64 * 64 * 4];
    int x, y;
    for (y = 0; y < 64; y++)
        for (x = 0; x < 64; x++) {
            float d = 31 - sqrtf((x - 31.5f) * (x - 31.5f) + (y - 31.5f) * (y - 31.5f));
            uint8_t *o = p + 4 * (64 * y + x);
            o[0] = o[1] = o[2] = 255, o[3] = (uint8_t)(d <= 0 ? 0 : d >= 1 ? 255 : 255 * d);
        }
    return draw_texture(p, 64, 64, 0);
}

int menu_init(const char *dir)
{
    char path[64];
    int i;
    snprintf(g_game_dir, sizeof g_game_dir, "%s", dir);
    if (!make_face(&g_text, "CRILL.TTF", "Crill") || !make_face(&g_title, "REVEL.TTF", "Revel"))
        return 0;
    g_disc = make_disc();
    g_big = picture("Arcade\\Balken\\big_ol1.TGA");
    for (i = 0; i < 5; i++) {
        snprintf(path, sizeof path, "Arcade\\Balken\\small_l%d.TGA", i + 1);
        g_bar[i] = picture(path);
    }
    find_levels();
    find_cars();
    g_set.track = g_set.track < g_nlevels ? g_set.track : 0;
    g_set.car = g_set.car < g_ncars ? g_set.car : 0;
    if (g_ncars && g_set.paint >= menu_paints(g_set.car))
        g_set.paint = 0;
    return g_nlevels > 0 && g_ncars > 0;
}

void menu_film(int w, int h, int tex, float u, float v, int fw, int fh)       /* a clip over everything */
{
    static const float full[4] = {1, 1, 1, 1};
    float uv[4] = {0.5f / 512, 0.5f / 512, u - 0.5f / 512, v - 0.5f / 512}, size = fh >= 480 ? 660.0f / fh : fh >= 240 ? 2.6f : 2.9f, x, y;
    measure(w, h);
    box(0, 0, g_wide, 720, -1, 0, 0, 0.02f, fh >= 480 ? 1 : 0.82f);
    if (tex < 0)
        return;
    x = (g_wide - fw * size) / 2, y = (690 - fh * size) / 2;
    box(x - 6, y - 6, fw * size + 12, fh * size + 12, -1, 0.45f, 0.45f, 0.5f, 1);
    box4(x, y, fw * size, fh * size, uv, tex, full, full);
    if (strstr(g_film_now, "reden_01"))
        box(0, 600, g_wide, 70, -1, 0, 0, 0.02f, 0.8f), centered(&g_text, 648, 24, g_film_tip, white);
    centered(&g_text, 690, 18, T("any key: go on", "beliebige Taste: weiter"), grey);
}
