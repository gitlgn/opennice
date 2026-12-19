/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - the original's clips, see video.h.
 *
 * AVI: RIFF of chunks; "hdrl" describes the streams, "movi" holds the pictures (nndc) and the sound (nnwb) in order.
 * Cinepak: a picture is cut into strips, a strip has two code books (V1, V4) of 2 x 2 blocks (four brightnesses and two
 * colour values); each 4 x 4 block is one V1 entry at double size or four V4 entries. Changes since the last picture
 * are sent for the books and for the blocks.
 * FLI (N.I.C.E. 1's shop): 256 colours; a picture is a list of pieces: colours, whole lines in runs, changed lines in runs. */
#define _CRT_SECURE_NO_WARNINGS
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "audio.h"
#include "data.h"
#include "draw.h"
#include "video.h"

#define SIZE 512                                         /* of the texture */
#define STRIPS 32

typedef struct { uint8_t c[4][3]; } block;               /* 2 x 2 points, red green blue */
typedef struct { block v1[256], v4[256]; } books;
typedef struct {
    uint8_t *file, *pcm;
    const uint8_t **at;                                  /* the pictures in the file */
    int *len, frames, shown, w, h, rate, channels, bits, video, audio;
    size_t npcm;
    double fps, time;
    uint8_t *rgba;                                       /* SIZE x SIZE; a still picture: w x h */
    uint8_t *index, colour[768];                         /* FLI: the picture in colour numbers */
    int still;
    books *book;
} clip;

static clip g_clip;
static int g_tex = -1, g_still = -1;

static uint32_t u32(const uint8_t *b) { return b[0] | b[1] << 8 | b[2] << 16 | (uint32_t)b[3] << 24; }
static int be16(const uint8_t *b) { return b[0] << 8 | b[1]; }
static uint8_t byte(int v) { return (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v); }

/* ---- Cinepak ---- */
static void read_book(block *b, int id, const uint8_t *p, const uint8_t *end)
{
    const int some = id & 1, grey = id & 4, n = grey ? 4 : 6;
    uint32_t flags = 0, mask = 0;
    int i, k;
    for (i = 0; i < 256; i++) {
        if (some && !(mask >>= 1)) {
            if (end - p < 4)
                return;
            flags = (uint32_t)be16(p) << 16 | (uint32_t)be16(p + 2), mask = 0x80000000u, p += 4;
        }
        if (some && !(flags & mask))
            continue;
        if (end - p < n)
            return;
        for (k = 0; k < 4; k++) {
            int y = p[k], u = grey ? 0 : (int8_t)p[4], v = grey ? 0 : (int8_t)p[5];
            b[i].c[k][0] = byte(y + 2 * v), b[i].c[k][1] = byte(y - u / 2 - v), b[i].c[k][2] = byte(y + 2 * u);
        }
        p += n;
    }
}

static void put(clip *c, int x, int y, const uint8_t *rgb)
{
    if (x < c->w && y < c->h)
        memcpy(c->rgba + 4 * (y * SIZE + x), rgb, 3);
}

static int read_blocks(clip *c, const books *b, int id, const uint8_t *p, const uint8_t *end, int x0, int y0, int x1, int y1)
{
    uint32_t flags = 0, mask = 0;
    int x, y, k, i;
#define BIT(to) do { if (!(mask >>= 1)) { if (end - p < 4) return 0; flags = (uint32_t)be16(p) << 16 | (uint32_t)be16(p + 2), mask = 0x80000000u, p += 4; } to = (flags & mask) != 0; } while (0)
    for (y = y0; y < y1; y += 4)
        for (x = x0; x < x1; x += 4) {
            int there = 1, fine = 0;
            if (id & 1)
                BIT(there);                              /* else as in the last picture */
            if (!there)
                continue;
            if (!(id & 2))
                BIT(fine);
            if (end - p < (fine ? 4 : 1))
                return 0;
            for (i = 0; i < 16; i++) {
                int px = i & 3, py = i >> 2;
                k = (px >> 1) | (py >> 1) << 1;          /* which quarter */
                put(c, x + px, y + py, fine ? b->v4[p[k]].c[(px & 1) | (py & 1) << 1] : b->v1[p[0]].c[k]);
            }
            p += fine ? 4 : 1;
        }
#undef BIT
    return 1;
}

static int decode(clip *c, const uint8_t *p, int len)    /* 0 = damaged, what could be read is shown */
{
    const uint8_t *end = p + len;
    int strips, i, y = 0, keep, good = 1;
    if (len == 0)
        return 1;                                        /* the same picture again */
    if (len < 10)
        return 0;
    keep = !(p[0] & 1), strips = be16(p + 8), p += 10;
    if (strips > STRIPS)
        return 0;
    for (i = 0; i < strips; i++) {
        const uint8_t *stop;
        int size, y0, x0, y1, x1;
        if (end - p < 12 || (size = be16(p + 2)) < 12)
            return 0;
        stop = size > end - p ? end : p + size;
        y0 = be16(p + 4), x0 = be16(p + 6), y1 = be16(p + 8), x1 = be16(p + 10);
        if (y0 == 0)
            y0 = y, y1 += y;                             /* measured from the end of the last strip */
        if (y1 > SIZE || x1 > SIZE)
            return 0;
        if (i > 0 && keep)
            c->book[i] = c->book[i - 1];
        for (p += 12; stop - p >= 4;) {
            int id = p[0], n = be16(p + 2);
            const uint8_t *q = p + 4, *to = n > stop - p ? stop : p + n;
            if (n < 4)
                return 0;
            if ((id & 0xf0) == 0x20)
                read_book(id & 2 ? c->book[i].v1 : c->book[i].v4, id, q, to);
            else if ((id & 0xf0) == 0x30)
                good &= read_blocks(c, &c->book[i], id, q, to, x0, y0, x1, y1);
            p = to;
        }
        p = stop, y = y1;
    }
    return good;
}

/* ---- FLI ---- */
static int fli_colours(clip *c, const uint8_t *p, const uint8_t *end)    /* 6 bits each */
{
    int n, at = 0, i;
    if (end - p < 2)
        return 0;
    for (n = p[0] | p[1] << 8, p += 2; n > 0; n--) {
        int count;
        if (end - p < 2)
            return 0;
        at += p[0], count = p[1] ? p[1] : 256, p += 2;
        if (end - p < 3 * count || at + count > 256)
            return 0;
        for (i = 0; i < 3 * count; i++)
            c->colour[3 * at + i] = (uint8_t)((p[i] & 63) * 255 / 63);
        at += count, p += 3 * count;
    }
    return 1;
}

static int fli_lines(clip *c, const uint8_t *p, const uint8_t *end, int whole)
{
    int y = 0, rows = c->h;
    if (!whole) {
        if (end - p < 4)
            return 0;
        y = p[0] | p[1] << 8, rows = p[2] | p[3] << 8, p += 4;
    }
    for (; rows > 0; rows--, y++) {
        int x = 0, n;
        uint8_t *to = c->index + y * c->w;
        if (end - p < 1 || y >= c->h)
            return 0;
        for (n = *p++; whole ? x < c->w : n > 0; n--) {
            int k, run;
            if (end - p < 2)
                return 0;
            if (!whole)
                x += *p++;
            k = (int8_t)*p++;
            run = whole ? k > 0 : k < 0, k = k < 0 ? -k : k;
            if (k == 0 && whole)
                return 0;
            if (x + k > c->w || end - p < (run ? (k > 0) : k))
                return 0;
            if (run)
                memset(to + x, *p++, (size_t)k);
            else
                memcpy(to + x, p, (size_t)k), p += k;
            x += k;
        }
    }
    return 1;
}

static int fli_decode(clip *c, const uint8_t *p, int len)
{
    const uint8_t *end = p + len;
    int i, x, y, good = 1;
    while (end - p >= 6) {
        uint32_t n = u32(p);
        const uint8_t *to = n < 6 || n > (size_t)(end - p) ? end : p + n;
        int kind = p[4] | p[5] << 8;
        if (n < 6)
            return 0;
        if (kind == 11)
            good &= fli_colours(c, p + 6, to);
        else if (kind == 12 || kind == 15)
            good &= fli_lines(c, p + 6, to, kind == 15);
        else
            good = 0;                                    /* N1's files have no other */
        p = to;
    }
    for (y = 0; y < c->h; y++)
        for (x = 0; x < c->w; x++)
            for (i = 0; i < 3; i++)
                c->rgba[4 * (y * SIZE + x) + i] = c->colour[3 * c->index[y * c->w + x] + i];
    return good;
}

static int fli_walk(clip *c, const uint8_t *b, size_t size, int fill)
{
    size_t o = 128;
    int n = 0, all = b[6] | b[7] << 8;                   /* one more follows: the way back to the first */
    c->w = b[8] | b[9] << 8, c->h = b[10] | b[11] << 8, c->fps = 15;
    while (n < all && o + 16 <= size) {
        uint32_t len = u32(b + o);
        if (len < 16 || len > size - o)
            break;
        if (b[o + 4] == 0xfa && b[o + 5] == 0xf1) {
            if (fill)
                c->at[n] = b + o + 16, c->len[n] = (int)len - 16;
            n++;
        }
        o += len;
    }
    return n;
}

static int show(clip *c, int i) { return c->index ? fli_decode(c, c->at[i], c->len[i]) : decode(c, c->at[i], c->len[i]); }

/* ---- AVI ---- */
static int walk(clip *c, const uint8_t *p, const uint8_t *end, int fill)
{
    int stream = -1, n = 0;
    c->npcm = fill ? 0 : c->npcm;
    /* lists are entered, not skipped: everything inside follows as if it stood here */
    while (end - p >= 8) {
        uint32_t len = u32(p + 4);
        const uint8_t *d = p + 8;
        if (!memcmp(p, "RIFF", 4) || !memcmp(p, "LIST", 4)) {
            p += 12;
            continue;
        }
        if (len > (size_t)(end - d))
            len = (uint32_t)(end - d);
        if (!memcmp(p, "avih", 4) && len >= 40)
            c->fps = u32(d) ? 1e6 / u32(d) : 15, c->w = (int)u32(d + 32), c->h = (int)u32(d + 36);
        else if (!memcmp(p, "strh", 4) && len >= 8) {
            stream++;
            if (!memcmp(d, "vids", 4) && c->video < 0)
                c->video = stream;
            else if (!memcmp(d, "auds", 4) && c->audio < 0)
                c->audio = stream;
        } else if (!memcmp(p, "strf", 4) && stream == c->video && len >= 20) {
            if (_strnicmp((const char *)d + 16, "cvid", 4))          /* the name in strh is wrong in some files */
                c->video = -2;
        } else if (!memcmp(p, "strf", 4) && stream == c->audio && len >= 16) {
            if ((d[0] | d[1] << 8) != 1)
                c->audio = -2;                           /* a sound format the clips do not have */
            c->channels = d[2] | d[3] << 8, c->rate = (int)u32(d + 4), c->bits = d[14] | d[15] << 8;
        } else if (p[0] >= '0' && p[0] <= '9' && p[1] >= '0' && p[1] <= '9') {
            int s = (p[0] - '0') * 10 + p[1] - '0';
            if (s == c->video && p[2] == 'd') {
                if (fill)
                    c->at[n] = d, c->len[n] = (int)len;
                n++;
            } else if (s == c->audio && p[2] == 'w') {
                if (fill)
                    memcpy(c->pcm + c->npcm, d, len);
                c->npcm += len;
            }
        }
        p = d + len + (len & 1);
    }
    return n;
}

static void drop(clip *c)
{
    free(c->file), free(c->pcm), free((void *)c->at), free(c->len), free(c->rgba), free(c->index), free(c->book);
    memset(c, 0, sizeof *c);
}

static int load(clip *c, const char *path)
{
    size_t size;
    int i;
    memset(c, 0, sizeof *c);
    c->video = c->audio = c->shown = -1;
    if ((c->file = n2d_load(path, &size)) == NULL)
        return 0;
    if (strlen(path) > 4 && !_stricmp(path + strlen(path) - 4, ".TGA")) {
        n2d_image im;
        if (!n2d_tga(c->file, size, &im)) {
            drop(c);
            return 0;
        }
        c->rgba = im.rgba, c->w = im.w, c->h = im.h, c->frames = c->still = 1, c->fps = 1 / 3.0;
        for (i = 0; i < c->w * c->h; i++)
            c->rgba[4 * i + 3] = 255;
        return 1;
    }
    if (size > 12 && !memcmp(c->file, "RIFF", 4))
        c->frames = walk(c, c->file, c->file + size, 0);
    else if (size > 128 && c->file[4] == 0x11 && c->file[5] == 0xaf) {
        c->frames = fli_walk(c, c->file, size, 0);
        if (c->w > 0 && c->h > 0 && c->w <= SIZE && c->h <= SIZE)
            c->index = calloc((size_t)c->w * (size_t)c->h, 1);
        if (!c->index)
            c->frames = 0;
    }
    if (c->frames > 0 && c->w > 0 && c->h > 0 && c->w <= SIZE && c->h <= SIZE) {
        c->at = malloc(sizeof *c->at * (size_t)c->frames), c->len = malloc(sizeof *c->len * (size_t)c->frames);
        c->pcm = malloc(c->npcm + 1), c->rgba = calloc(SIZE * SIZE, 4), c->book = calloc(STRIPS, sizeof *c->book);
        if (c->at && c->len && c->pcm && c->rgba && c->book) {
            if (c->index)
                fli_walk(c, c->file, size, 1);
            else
                walk(c, c->file, c->file + size, 1);
            for (i = 0; i < SIZE * SIZE; i++)
                c->rgba[4 * i + 3] = 255;
            return 1;
        }
    }
    drop(c);
    return 0;
}

/* ---- playing ---- */
int video_open(const char *path)
{
    video_close();
    if (!load(&g_clip, path))
        return 0;
    if (g_clip.npcm && g_clip.audio >= 0)
        audio_clip(g_clip.pcm, g_clip.npcm, g_clip.channels, g_clip.rate, g_clip.bits);
    return 1;
}

void video_close(void)
{
    audio_clip(NULL, 0, 1, 22050, 8);                    /* first, it reads the memory */
    drop(&g_clip);
}

int video_step(double dt)
{
    clip *c = &g_clip;
    int due, fresh = 0;
    if (!c->frames)
        return 0;
    if (c->still) {
        if (c->shown < 0)                                /* sizes differ: a texture of its own each time; they are few */
            g_still = draw_texture(c->rgba, c->w, c->h, 1), c->shown = 0;
        return (c->time += dt) * c->fps < 1;
    }
    due = (int)(c->time * c->fps);
    c->time += dt;
    while (c->shown < due && c->shown + 1 < c->frames)
        c->shown++, show(c, c->shown), fresh = 1;
    if (fresh)
        g_tex = draw_texture_again(g_tex, c->rgba, SIZE, SIZE);
    return due < c->frames;
}

int video_picture(float *w, float *h)
{
    if (!g_clip.frames || g_clip.shown < 0)
        return -1;
    if (g_clip.still) {
        *w = *h = 1;
        return g_still;
    }
    *w = (float)g_clip.w / SIZE, *h = (float)g_clip.h / SIZE;
    return g_tex;
}

void video_size(int *w, int *h) { *w = g_clip.w, *h = g_clip.h; }

int video_check(const char *path, int *frames, int *bad)
{
    clip c;
    int i;
    if (!load(&c, path))
        return 0;
    *frames = c.frames, *bad = 0;
    for (i = 0; i < c.frames; i++)
        *bad += !c.still && !show(&c, i);
    drop(&c);
    return 1;
}
