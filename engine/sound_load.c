/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - the sounds of a level: the general list (0x430022), two per car (0x4304e3)
 * and the track's ambient tables (0x4305ca..0x430c89). C version of tools/sound_load.py,
 * see there for the notes. What the original does with a sample is the program's matter
 * (n2_load_sample); a sample that is missing is left out instead of ending the race. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "world.h"

#define TABLE   0x4c2500u
#define ZONES   0x4c1f00u
#define SPOTS  0x4c1700u

static int number(const char *s)                         /* 0x42e9e0 */
{
    int neg = *s == '-', v = 0;
    for (s += neg; *s; s++)
        if (*s != ' ')
            v = v * 10 + *s - '0';
    return neg ? -v : v;
}

static double dist2(uint32_t r, uint32_t p)
{
    double x = F(n2_f32(r) - n2_f32(p)), y = F(n2_f32(r + 4) - n2_f32(p + 4)), z = F(n2_f32(r + 8) - n2_f32(p + 8));
    return x * x + y * y + z * z;
}

static void hear_range(uint32_t p)                       /* 0x430999: the road points from which it is heard */
{
    uint32_t road = n2_u32(ROAD_BASE);
    int n = n2_i32(ROAD_COUNT), j, near_ = 0, way;
    double best = 0, r;
    for (j = 0; j < n; j++) {
        double d = F(dist2(road + ROAD_SIZE * (uint32_t)j, p));
        if (!j || d < best)
            best = d, near_ = j;
    }
    r = F(n2_f32(p + 0xc) * n2_f32(p + 0x10) / 0.1);
    r = F(r * 10.0);
    r = F(r * r);
    for (way = -1; way <= 1; way += 2) {
        int left = n;
        for (j = near_; ; ) {
            j = (j + way + n) % n;
            if (dist2(road + ROAD_SIZE * (uint32_t)j, p) > r || --left == 0)
                break;
        }
        n2_put_i16(p + (way < 0 ? 0x1c : 0x1e), (int16_t)j);
    }
}

static void ambient(const char *track, const char *level)
{
    static const int field[7] = {2, 8, 4, 0x10, 0x12, 0xc, 0xe};
    char path[128], *text, *t, *line;
    uint8_t *b;
    size_t size;
    int k, npoint, nzone, ntable = 0;
    n2_put_u32(0x4c16fc, 0), n2_put_u32(0x4c3104, 0), n2_put_u32(0x4c16f0, 0);
    if (!(n2_u32(0x4d3e3c) & 0x8000u))
        return;
    snprintf(path, sizeof path, "%s\\Sounds.txt", track);
    if ((text = t = (char *)n2_load_file(path, NULL)) == NULL)
        return;
    while (ntable < 64 && (line = n2_text_line(&t)) != NULL) {
        uint32_t e = TABLE + 0x30u * (uint32_t)ntable;
        char *f = line, *c;
        n2_copy(e, 0x46e0c0, 0x30);
        if ((c = strchr(f, ',')) != NULL)
            *c++ = 0;
        n2_wr(e + 0x14, f, (unsigned)(strlen(f) < 23 ? strlen(f) + 1 : 23));
        snprintf(path, sizeof path, "%s\\Sounds\\%s", track, f);
        n2_put_i16(e + 0x2c, (int16_t)n2_load_sample(path, 0));
        for (k = -1; k < 7 && c; k++) {
            f = c;
            if ((c = strchr(f, ',')) != NULL)
                *c++ = 0;
            if (k < 0)
                n2_put_i16(e, (int16_t)number(f));
            else if (field[k] == 8)
                n2_put_f32(e + 8, F(number(f)) * 0.01);
            else
                n2_put_i16(e + (uint32_t)field[k], (int16_t)number(f));
        }
        ntable++;
    }
    free(text);
    n2_put_u32(0x4c16fc, (uint32_t)ntable);

    snprintf(path, sizeof path, "%s\\%s.snd", track, level);
    if ((b = n2_load_file(path, &size)) == NULL)
        return;
    npoint = size < 8 ? 0 : b[0] | b[1] << 8, nzone = size < 8 ? 0 : b[2] | b[3] << 8;
    if (npoint > 64 || nzone > 64 || size < 8 + 20 * (size_t)npoint + 8 * (size_t)nzone)
        npoint = nzone = 0;
    for (k = 0; k < npoint; k++) {
        const uint8_t *s = b + 8 + 20 * k;
        uint32_t p = SPOTS + 0x20u * (uint32_t)k;
        int16_t h[4];
        memcpy(h, s + 12, 8);
        n2_wr(p, s, 12);
        if (n2_u32(0x4b2d98))                            /* mirrored; the original forgets it and hears them in the wrong places */
            n2_put_u32(p, n2_u32(p) ^ 0x80000000u);
        n2_put_f32(p + 0xc, (double)h[0] * 0.01), n2_put_f32(p + 0x10, (double)h[1] * 0.1);
        n2_put_i16(p + 0x14, (int16_t)(h[3] >= 0 && h[3] < ntable ? n2_i16(TABLE + 0x2c + 0x30u * (uint32_t)h[3]) : -1));
        n2_put_i16(p + 0x16, h[2]), n2_put_i16(p + 0x18, h[3]), n2_put_i16(p + 0x1a, -1);
        hear_range(p);
    }
    for (k = 0; k < nzone; k++) {
        uint32_t z = ZONES + 0x18u * (uint32_t)k;
        int16_t h[4];
        memcpy(h, b + 8 + 20 * npoint + 8 * k, 8);
        n2_put_i16(z, h[0]), n2_put_i16(z + 2, h[1]), n2_put_i16(z + 4, h[2]);
        n2_put_i16(z + 6, (int16_t)(h[2] >= 0 && h[2] < ntable ? n2_i16(TABLE + 0x2c + 0x30u * (uint32_t)h[2]) : -1));
        n2_put_i16(z + 0x10, -1), n2_put_i16(z + 0x12, -1), n2_put_i16(z + 0x14, 0);
    }
    free(b);
    n2_put_u32(0x4c3104, (uint32_t)npoint), n2_put_u32(0x4c16f0, (uint32_t)nzone);
}

void n2_load_sounds(const char *track, const char *level)
{
    char path[128], code[13];
    uint32_t a, k;
    int c;
    for (a = 0x46e040; n2_u32(a); a += 4) {
        n2_text(n2_u32(a), path, sizeof path);
        n2_load_sample(path, 1);
    }
    for (c = 0; c < n2_i32(CAR_COUNT); c++) {
        static const char *const file[3] = {"motor", "motor2", "hupe"};
        a = CARS + CAR_SIZE * (uint32_t)c;
        n2_text(N2_CAR_TYPES + 512u * (uint32_t)n2_i16(a + 0x5c), code, sizeof code);
        for (k = 0; k < 3; k++) {
            int h;
            snprintf(path, sizeof path, "Autos\\%s\\%s.wav", code, file[k]);
            h = n2_load_sample(path, 0);
            if (k == 2)
                n2_put_u32(a + 0x71c, (uint32_t)h);
            else {                                       /* the engine runs all the time */
                uint32_t v[3];
                v[0] = (uint32_t)h, v[1] = 1, v[2] = 2;
                n2_put_u32(a + 0x720 + 8 * k, (uint32_t)h);
                n2_put_u32(a + 0x724 + 8 * k, h < 0 ? 0xffffffffu : n2_fx(0x452580, 3, v));
            }
        }
    }
    ambient(track, level);
}
