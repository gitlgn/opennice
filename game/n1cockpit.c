/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - open reimplementation of N.I.C.E. 2
 * N.I.C.E. 1's cockpit (own addition, see n1cockpit.h). Everything is read out of the player's N1 folder when it is first
 * needed: the table paint -> panel out of nice1.exe itself, the panels out of PANELS\, the monitor's parts out of
 * Div\monitor.tga. Places are N1's, on its screen of 640 x 480 (nice1.exe 0x4076c2..0x4079fe, 0x41e427..0x41e895,
 * docs/formats.md "N.I.C.E. 1's cockpit"); the panel as high as on N1's 4:3 screen, its bottom on the window's bottom, in the
 * middle; on wider windows its outer columns are drawn out to the sides below the top of its solid middle. */
#include "n1cockpit.h"
#include "n1track.h"
#include "data.h"
#include "draw.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { IMPALA, MUSTANG, HELLCAT };
enum { MAXPAIRS = 96, MAXTEX = 8, MON_W = 640, MON_H = 734 };

typedef struct { char car[12], paint[16], day[48], night[48]; } pair;
static pair g_pair[MAXPAIRS];
static int g_npairs = -1;
static struct { char path[48]; int tex, w, h, top; } g_tex[MAXTEX];     /* top: the first row that is mostly solid in the middle half */
static int g_ntex, g_monitor = -2;
static int g_w, g_h;                                     /* window */
static float g_s, g_x0, g_light = 1;                                  /* window pixels per N1 pixel, where N1's screen begins */

/* "?TxPages\<car>\<paint>.TGA", "?Panels\<car>\<day>.tga", "Panels\<car>\<night>.tga": three strings after each other */
static const char *next_string(const char *p, const char *end)
{
    while (p < end && *p)
        p++;
    return p < end ? p + 1 : end;
}

static int read_pairs(void)
{
    char path[300];
    size_t n, i;
    uint8_t *b;
    g_npairs = 0;
    if (!n1_dir()[0])
        return 0;
    snprintf(path, sizeof path, "%s\\nice1.exe", n1_dir());
    if ((b = n2d_load_file(path, &n)) == NULL)
        return 0;
    for (i = 0; i + 16 < n && g_npairs < MAXPAIRS; i++) {
        const char *s = (const char *)b + i, *end = (const char *)b + n, *d, *k, *a, *z;
        pair *p = &g_pair[g_npairs];
        if (_strnicmp(s, "TxPages\\", 8) || i == 0 || b[i - 1] != '?')
            continue;
        d = next_string(s, end), d += d < end && *d == '?';
        k = next_string(d, end);
        if (_strnicmp(d, "Panels\\", 7) || _strnicmp(k, "Panels\\", 7) || strlen(d) >= sizeof p->day || strlen(k) >= sizeof p->night)
            continue;
        a = s + 8, z = strchr(a, '\\');
        if (!z || z - a >= (int)sizeof p->car || !strrchr(z, '.') || strrchr(z, '.') - z - 1 >= (int)sizeof p->paint)
            continue;
        snprintf(p->car, sizeof p->car, "%.*s", (int)(z - a), a);
        snprintf(p->paint, sizeof p->paint, "%.*s", (int)(strrchr(z, '.') - z - 1), z + 1);
        snprintf(p->day, sizeof p->day, "%s", d), snprintf(p->night, sizeof p->night, "%s", k);
        g_npairs++;
        i = (size_t)(k - (const char *)b);
    }
    free(b);
    return g_npairs;
}

static int load(const char *rel, int *w, int *h, int *top)         /* a picture of the N1 folder as a texture, black see-through */
{
    char path[300];
    uint8_t *b;
    size_t n;
    n2d_image im;
    int i, t = -1;
    for (i = 0; i < g_ntex; i++)
        if (!_stricmp(g_tex[i].path, rel)) {
            *w = g_tex[i].w, *h = g_tex[i].h, *top = g_tex[i].top;
            return g_tex[i].tex;
        }
    snprintf(path, sizeof path, "%s\\%s", n1_dir(), rel);
    if ((b = n2d_load_file(path, &n)) == NULL)
        return -1;
    if (n2d_tga(b, n, &im)) {
        int x, y, solid = 0;
        t = draw_texture(im.rgba, im.w, im.h, 1);
        *w = im.w, *h = im.h;
        for (y = 0; y < im.h && solid * 4 < im.w; y++)
            for (solid = 0, x = im.w / 4; x < im.w * 3 / 4; x++)
                solid += im.rgba[((size_t)y * im.w + x) * 4 + 3] != 0;
        *top = y > 0 ? y - 1 : 0;
        free(im.rgba);
    }
    free(b);
    if (t >= 0) {
        i = g_ntex < MAXTEX ? g_ntex++ : MAXTEX - 1;     /* the last place is taken again: paints change seldom */
        snprintf(g_tex[i].path, sizeof g_tex[i].path, "%s", rel), g_tex[i].tex = t, g_tex[i].w = *w, g_tex[i].h = *h, g_tex[i].top = *top;
    }
    return t;
}

int n1cockpit_ready(void)
{
    if (g_npairs < 0)
        read_pairs();
    return g_npairs > 0;
}

/* N1 cars: the panel of their paint (N1's own table); others: the Mustang's black dashboard or the Hellcat's, as chosen */
static const char *panel(const n1cockpit_state *s, int *car)
{
    static const char *const generic[2][2] = {{"Panels\\Mustang\\mustang1.tga", "Panels\\Mustang\\mustang1n.tga"},
                                              {"Panels\\HellCat\\hellcock.tga", "Panels\\HellCat\\hellcockn.tga"}};
    const char *p = generic[s->hellcat != 0][s->night != 0];
    int i;
    for (i = 0; i < g_npairs && s->paint; i++)
        if (!_stricmp(g_pair[i].paint, s->paint) && s->car && !_strnicmp(s->car, "N1", 2)) {
            p = s->night ? g_pair[i].night : g_pair[i].day;
            break;
        }
    *car = strstr(p, "ell") || strstr(p, "ELL") ? HELLCAT : strstr(p, "mpala") || strstr(p, "MPALA") ? IMPALA : MUSTANG;
    return p;
}

/* ---- drawing in N1's screen coordinates (640 x 480, the panel's bottom on the window's bottom) ---- */
static void to_ndc(float x, float y, float *out)
{
    out[0] = (g_x0 + x * g_s) / g_w * 2 - 1, out[1] = 1 - (g_h - (480 - y) * g_s) / g_h * 2;
}

static void quad(int tex, float x, float y, float w, float h, float u0, float v0, float u1, float v1)
{
    static const int corner[6] = {0, 1, 2, 0, 2, 3};
    draw_vertex v[6];
    int i;
    memset(v, 0, sizeof v);
    for (i = 0; i < 6; i++) {
        int c = corner[i], r = c == 1 || c == 2, d = c > 1;
        to_ndc(x + (r ? w : 0), y + (d ? h : 0), v[i].pos);
        v[i].uv[0] = r ? u1 : u0, v[i].uv[1] = d ? v1 : v0;
        v[i].color[0] = v[i].color[1] = v[i].color[2] = g_light, v[i].a = 1;
    }
    draw_ui(v, 6, tex);
}

static void blit(int sx, int sy, int w, int h, float dx, float dy)      /* a part of Div\monitor.tga, as nice1.exe 0x41e8a8 */
{
    const float e = 0.25f;
    if (g_monitor >= 0)
        quad(g_monitor, dx, dy, (float)w, (float)h, (sx + e) / MON_W, (sy + e) / MON_H, (sx + w - e) / MON_W, (sy + h - e) / MON_H);
}

static void small_digits(const char *t, float x, float y, int colour)  /* 0x41dc8c: 9 x 10, green, yellow, red */
{
    for (; *t; t++, x += 9)
        if (*t >= '0' && *t <= '9')
            blit((*t - '0') * 10, 182 + 10 * colour, 9, 10, x, y);
}

static void green_digits(const char *t, float x, float y)       /* 0x41da44: the big green figures, 28 x 52 */
{
    for (; *t; t++, x += 28)
        if (*t >= '0' && *t <= '9')
            blit((*t - '0') * 32, 420, 28, 52, x, y);
}

static void needle(float cx, float cy, float a)           /* 0x40bb6c: a from straight up, clockwise; own shape and colour */
{
    static const float shape[5][2] = {{0, 47}, {-2.2f, 0}, {2.2f, 0}, {-1.3f, -9}, {1.3f, -9}};
    static const int tri[9] = {0, 1, 2, 1, 2, 4, 1, 4, 3};
    float p[5][2], c = cosf(a), s = sinf(a);
    draw_vertex v[9];
    int i;
    for (i = 0; i < 5; i++)
        p[i][0] = cx + shape[i][0] * c + shape[i][1] * s, p[i][1] = cy - (-shape[i][0] * s + shape[i][1] * c);
    memset(v, 0, sizeof v);
    for (i = 0; i < 9; i++) {
        to_ndc(p[tri[i]][0], p[tri[i]][1], v[i].pos);
        v[i].color[0] = 1, v[i].color[1] = tri[i] == 0 ? 0.55f : 0.25f, v[i].color[2] = 0.08f, v[i].a = 1;
    }
    draw_ui(v, 9, -1);
}

static int level(float percent) { return percent > 70 ? 2 : percent > 50 ? 1 : 0; }

/* N2's items with a picture and a name in N1's monitor: N1's number (MGUN, MISSILE, CB MODULE, MINE, TIRE SLASH, OIL,
 * EMP ROCKET, NAILS, BALLS, N. BOOSTER, SUCTION D, REPAIR KIT), -1 = none of N1's */
static int n1_item(int slot)
{
    switch (slot) {
    case 0: return 0;       /* Gatling */
    case 1: return 5;       /* oil */
    case 2: return 7;       /* nails */
    case 4: return 4;       /* slicer */
    case 5: return 3;       /* mines */
    case 6: return 1;       /* homing missile */
    case 7: return 6;       /* EMP missile */
    case 9: return 11;      /* repair */
    case 11: return 10;     /* ground effect */
    case 22: return 8;      /* N1's ball bearings (n1arms.c) */
    default: return -1;
    }
}

static int status(const n1cockpit_state *s)              /* the line under the name: READY, ACTIVE, ..., EMPTY */
{
    if (s->flat)
        return 5;
    if (s->damage > 0.7f)
        return 4;
    return s->ammo <= 0 ? 8 : s->active ? 1 : 0;
}

float n1cockpit_top(int w, int h, const n1cockpit_state *s)
{
    int car, pw, ph, top;
    if (!n1cockpit_ready() || load(panel(s, &car), &pw, &ph, &top) < 0)
        return -1;
    return h - (ph - top) * fminf((float)w / 640, (float)h / 480);
}

void n1cockpit_draw(int w, int h, const n1cockpit_state *s)
{
    /* places on N1's screen per car: needles' centres, the monitor's picture, name, load, labels, status, damage and
     * item figures; the Hellcat has bars and green figures instead of needles */
    static const short at[3][16] = {
        {190, 405, 371, 404, 556, 363, 556, 351, 613, 371, 557, 434, 557, 420, 556, 403},
        {209, 423, 347, 414, 556, 363, 556, 351, 613, 371, 557, 434, 557, 420, 556, 403},
        {0, 0, 0, 0, 204, 357, 82, 411, 102, 429, 66, 467, 364, 352, 65, 451}};
    static const short figures[3][4] = {{603, 420, 599, 434}, {603, 420, 599, 434}, {411, 352, 108, 467}};
    char t[16];
    int car, pw, ph, top, tex, item, de = s->german != 0;
    const char *p;
    float dmg = s->damage * 100;
    if (!n1cockpit_ready() || w <= 0 || h <= 0)
        return;
    if (g_monitor == -2) {
        int mw, mh, mt;
        g_monitor = load("Div\\monitor.tga", &mw, &mh, &mt);
        if (g_monitor >= 0 && (mw != MON_W || mh != MON_H))
            g_monitor = -1;
    }
    p = panel(s, &car);
    if ((tex = load(p, &pw, &ph, &top)) < 0)
        return;
    g_w = w, g_h = h, g_s = fminf((float)w / 640, (float)h / 480), g_x0 = (w - 640 * g_s) / 2;
    quad(tex, 0, 480.0f - ph, 640, (float)ph, 0, 0, 1, 1);
    if (g_x0 > 0.5f) {                                   /* the sides: the outer columns drawn out, from the dashboard's top down */
        float side = g_x0 / g_s + 1, y = 480.0f - ph + top, v = (top + 0.5f) / ph;
        g_light = 0.55f;                                 /* darker: they are only a continuation */
        quad(tex, -side, y, side, (float)(ph - top), 0.5f / pw, v, 0.5f / pw, 1);
        quad(tex, 640, y, side, (float)(ph - top), 1 - 0.5f / pw, v, 1 - 0.5f / pw, 1);
        g_light = 1;
    }
    if (car == HELLCAT) {                                /* 0x407880: revolutions and turbine in four steps, the speed in green */
        int r = (int)lrintf(s->rpm * 0.0004f), k = (int)lrintf((s->heat < 0 ? 0 : s->heat > 1 ? 1 : s->heat) * 3);
        r = r < 0 ? 0 : r > 3 ? 3 : r;
        blit(434, r * 14 + 2, 55, 13, 474, 353);
        blit(434, k * 14 + 2, 55, 13, 108, 353);
        snprintf(t, sizeof t, "%03d", (int)lrintf(fabsf(s->kmh) * (s->mph ? 0.621118f : 1)) % 1000);
        green_digits(t, 273, 329);
        blit(354, s->mph ? 456 : 438, 34, 12, 359, 367);
    } else {                                             /* 0x407821: the angles as nice1.exe computes them */
        float rpm = s->rpm < 0 ? 0 : s->rpm > 11000 ? 11000 : s->rpm, kmh = fabsf(s->kmh) > 440 ? 440 : fabsf(s->kmh);
        needle(at[car][0], at[car][1], rpm * 0.00043478262f - 2.08f);
        needle(at[car][2], at[car][3], kmh / 90 - 2.3f);
    }
    /* the monitor (0x41e4a5) */
    item = s->weapon >= 0 ? n1_item(s->weapon) : -1;
    if (s->weapon >= 0) {
        int n = s->ammo < 0 ? 0 : s->ammo;
        if (item >= 0) {
            blit(320 + 56 * (item & 1), 38 * (item >> 1), 56, 36, at[car][4], at[car][5]);
            blit(de ? 76 : 0, 12 * item, 73, 12, at[car][6], at[car][7]);
        } else if (s->icons >= 0) {                      /* N2's picture of it, as menu_weapon picks it */
            int c = s->weapon > 14 ? s->weapon == 20 ? 15 : 13 : s->weapon;
            quad(s->icons, at[car][4], at[car][5], 48, 36, ((c & 3) * 64 + 0.5f) / 256, ((c >> 2) * 48 + 0.5f) / 256,
                 ((c & 3) * 64 + 63.5f) / 256, ((c >> 2) * 48 + 47.5f) / 256);
        }
        if (n <= 5)
            blit(152 + 18 * n, 214, 18, 20, at[car][8], at[car][9]);
        else {
            snprintf(t, sizeof t, "%d", n > 99 ? 99 : n);
            small_digits(t, at[car][8] + 1.0f, at[car][9] + 5.0f, 0);
        }
        blit(78, de ? 214 : 224, 70, 10, at[car][10], at[car][11]);
        blit(de ? 234 : 152, 12 * status(s), 82, 12, at[car][14], at[car][15]);
        snprintf(t, sizeof t, "%02d", (int)lrintf(s->left * 100) > 99 ? 99 : (int)lrintf(s->left * 100));
        small_digits(t, figures[car][2], figures[car][3], level(100 - s->left * 100));
    }
    blit(0, de ? 214 : 224, 76, 10, at[car][12], at[car][13]);
    snprintf(t, sizeof t, "%02d", (int)lrintf(dmg) > 99 ? 99 : (int)lrintf(dmg));
    small_digits(t, figures[car][0], figures[car][1], level(dmg));
}
