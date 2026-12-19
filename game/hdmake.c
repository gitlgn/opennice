/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - open reimplementation of N.I.C.E. 2
 * The HD add-on (hdmake.h). One picture after the other, each by its own run of the upscaler with a time limit, so that
 * nothing can hang; what is done stays done. The model file is read, never run: only its weights are taken. */
#define _CRT_SECURE_NO_WARNINGS
#define WIN32_LEAN_AND_MEAN
#include "hdmake.h"
#include "data.h"
#include "demo.h"
#include "n1track.h"
#include <windows.h>
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TOOL_EXE "realesrgan-ncnn-vulkan.exe"
#define MODEL_PTH "4x_HDCube_200k.pth"
#define MODEL_TPL "realesrgan-x4plus.param"            /* the same network (RRDB 64 x 23) out of Real-ESRGAN's models */
#define TEXT_MODEL "realesr-animevideov3-x4"            /* for lettering (N1's signs and adverts): HDCube frays small letters */
#define LIMIT_MS 60000

static hd_state g_hd;
static CRITICAL_SECTION g_lock;
static int g_lock_made;
static HANDLE g_thread, g_job;
static volatile LONG g_quit;
static char g_home[260], g_tool[300], g_work[320], g_models[320], g_out[300];   /* the upscaler wants "models" in the path */

static void lock(void)
{
    if (!g_lock_made)
        InitializeCriticalSection(&g_lock), g_lock_made = 1;
    EnterCriticalSection(&g_lock);
}
static void unlock(void) { LeaveCriticalSection(&g_lock); }
static void say(const char *why)
{
    lock();
    snprintf(g_hd.why, sizeof g_hd.why, "%s", why);
    unlock();
}

static void paths(void)
{
    if (g_home[0])
        return;
    GetModuleFileNameA(NULL, g_home, sizeof g_home);
    if (strrchr(g_home, '\\'))
        *strrchr(g_home, '\\') = 0;
    snprintf(g_tool, sizeof g_tool, "%s\\hdtool", g_home);
    snprintf(g_work, sizeof g_work, "%s\\work", g_tool);
    snprintf(g_models, sizeof g_models, "%s\\models", g_tool);
    snprintf(g_out, sizeof g_out, "%s\\hd", g_home);
}

static int there(const char *path) { return GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES; }

int hd_tool_there(void)
{
    char p[400];
    paths();
    snprintf(p, sizeof p, "%s\\" TOOL_EXE, g_tool);
    if (!there(p))
        return 0;
    snprintf(p, sizeof p, "%s\\" MODEL_PTH, g_tool);
    return there(p);
}

static uint8_t *read_file(const char *path, size_t *n)
{
    FILE *f = fopen(path, "rb");
    uint8_t *b = NULL;
    long k;
    if (!f)
        return NULL;
    if (!fseek(f, 0, SEEK_END) && (k = ftell(f)) > 0 && !fseek(f, 0, SEEK_SET) && (b = malloc((size_t)k + 1)) != NULL) {
        if (fread(b, 1, (size_t)k, f) != (size_t)k)
            free(b), b = NULL;
        else
            *n = (size_t)k, b[k] = 0;
    }
    fclose(f);
    return b;
}

static int write_file(const char *path, const void *a, size_t na, const void *b, size_t nb)   /* via .tmp, then in place */
{
    char tmp[420];
    FILE *f;
    int ok;
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    if ((f = fopen(tmp, "wb")) == NULL)
        return 0;
    ok = fwrite(a, 1, na, f) == na && (!nb || fwrite(b, 1, nb, f) == nb);
    ok = !fclose(f) && ok;
    if (ok)
        ok = MoveFileExA(tmp, path, MOVEFILE_REPLACE_EXISTING) != 0;
    if (!ok)
        DeleteFileA(tmp);
    return ok;
}

static void make_dirs(const char *path)                  /* every folder of path; the last part is a file */
{
    char d[420], *p;
    snprintf(d, sizeof d, "%s", path);
    for (p = strchr(d + 3, '\\'); p; p = strchr(p + 1, '\\'))
        *p = 0, CreateDirectoryA(d, NULL), *p = '\\';
}

static uint32_t u16(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8; }
static uint32_t u32(const uint8_t *p) { return u16(p) | u16(p + 2) << 16; }

/* ---- the model: weights out of the .pth (a zip, stored), written for ncnn beside the network of the template ---- */
static uint16_t half(float f)
{
    uint32_t x, sign, e, m;
    memcpy(&x, &f, 4);
    sign = x >> 16 & 0x8000, e = x >> 23 & 255, m = x & 0x7fffff;
    if (e == 255)
        return (uint16_t)(sign | 0x7c00 | (m ? 0x200 : 0));
    if (e > 142)
        return (uint16_t)(sign | 0x7c00);
    if (e < 113) {                                        /* small: subnormal or zero */
        if (e < 102)
            return (uint16_t)sign;
        m |= 0x800000;
        {
            uint32_t shift = 126 - e, h = m >> shift, rest = m & ((1u << shift) - 1), mid = 1u << (shift - 1);
            if (rest > mid || (rest == mid && (h & 1)))
                h++;
            return (uint16_t)(sign | h);
        }
    }
    {
        uint32_t h = (e - 112) << 10 | m >> 13, rest = m & 0x1fff;
        if (rest > 0x1000 || (rest == 0x1000 && (h & 1)))
            h++;
        return (uint16_t)(sign | h);
    }
}

static int make_model(void)
{
    char pth[400], tpl[400], out[400];
    uint8_t *z, *t, *bin = NULL;
    size_t nz, nt, e, at, nb = 0, room;
    long off[702], len[702];
    int i, convs = 0, found = 0, ok = 0;
    const char *line;
    snprintf(out, sizeof out, "%s\\HDCube.bin", g_models);
    if (there(out))
        return 1;
    snprintf(pth, sizeof pth, "%s\\" MODEL_PTH, g_tool);
    snprintf(tpl, sizeof tpl, "%s\\" MODEL_TPL, g_tool);
    if ((z = read_file(pth, &nz)) == NULL || (t = read_file(tpl, &nt)) == NULL) {
        free(z);
        say("The add-on is not complete|Der Zusatz ist nicht vollst\xe4ndig");
        return 0;
    }
    for (i = 0; i < 702; i++)
        off[i] = len[i] = -1;
    for (e = nz >= 22 ? nz - 22 : 0; e && u32(z + e) != 0x06054b50 && nz - e < 66000; e--)
        ;
    if (nz >= 22 && u32(z + e) == 0x06054b50)
        for (at = u32(z + e + 16), i = (int)u16(z + e + 10); i && at + 46 <= nz && u32(z + at) == 0x02014b50; i--) {
            const uint8_t *c = z + at;
            size_t k = u16(c + 28), local = u32(c + 42);
            const char *name = (const char *)c + 46, *slash;
            if (k > nz - at - 46)
                break;
            for (slash = name + k; slash > name && slash[-1] != '/'; slash--)
                ;
            if (slash - name >= 6 && !memcmp(slash - 6, "/data/", 6) && u16(c + 10) == 0 && u32(c + 20) == u32(c + 24) && local + 30 <= nz) {
                int idx = 0, digits = 0;
                const char *p;
                for (p = slash; p < name + k && *p >= '0' && *p <= '9' && digits < 4; p++, digits++)
                    idx = idx * 10 + (*p - '0');
                if (p == name + k && digits && idx < 702 && u32(z + local) == 0x04034b50) {
                    size_t data = local + 30 + u16(z + local + 26) + u16(z + local + 28);
                    if (data <= nz && u32(c + 24) <= nz - data)
                        off[idx] = (long)data, len[idx] = (long)u32(c + 24), found++;
                }
            }
            at += 46 + k + u16(c + 30) + u16(c + 32);
        }
    room = nz / 2 + 351 * 4 + 64;
    if (found == 702 && (bin = malloc(room)) != NULL)
        for (line = (const char *)t, ok = 1; ok && line && *line; line = strchr(line, '\n') ? strchr(line, '\n') + 1 : NULL) {
            const char *w6, *w0, *end = strchr(line, '\n');
            long weights, outs;
            int k;
            if (strncmp(line, "Convolution", 11))
                continue;
            w0 = strstr(line, " 0="), w6 = strstr(line, " 6=");
            if (!w0 || !w6 || (end && (w0 > end || w6 > end)) || convs >= 351) {
                ok = 0;
                break;
            }
            outs = atol(w0 + 3), weights = atol(w6 + 3);
            if (len[2 * convs] != weights * 4 || len[2 * convs + 1] != outs * 4 || nb + 4 + (size_t)weights * 2 + (size_t)outs * 4 > room) {
                ok = 0;                                   /* not the network of the template */
                break;
            }
            bin[nb++] = 0x47, bin[nb++] = 0x6b, bin[nb++] = 0x30, bin[nb++] = 0x01;   /* 0x01306B47: half floats follow */
            for (k = 0; k < weights; k++) {
                float f;
                uint16_t h;
                memcpy(&f, z + off[2 * convs] + 4 * (size_t)k, 4);
                h = half(f);
                memcpy(bin + nb, &h, 2), nb += 2;
            }
            memcpy(bin + nb, z + off[2 * convs + 1], (size_t)outs * 4), nb += (size_t)outs * 4;
            convs++;
        }
    if (ok && convs == 351) {
        char par[400];
        snprintf(par, sizeof par, "%s\\HDCube.param", g_models);
        make_dirs(out);
        ok = write_file(par, t, nt, NULL, 0) && write_file(out, bin, nb, NULL, 0);
    } else
        ok = 0;
    if (!ok)
        say("The model file is not the expected one|Die Modelldatei ist nicht die erwartete");
    free(bin), free(z), free(t);
    return ok;
}

static int text_model(void)                              /* Real-ESRGAN's own model, unchanged: beside the tool, copied to models */
{
    static const char *const ext[2] = {"param", "bin"};
    char from[400], to[400];
    int k;
    for (k = 0; k < 2; k++) {
        snprintf(to, sizeof to, "%s\\" TEXT_MODEL ".%s", g_models, ext[k]);
        snprintf(from, sizeof from, "%s\\" TEXT_MODEL ".%s", g_tool, ext[k]);
        if (!there(to) && !there(from))
            return 0;
        make_dirs(to);
        if (!there(to) && !CopyFileA(from, to, FALSE))
            return 0;
    }
    return 1;
}

/* ---- PNG, only what the upscaler needs: written stored, read 8-bit RGB(A) ---- */
static uint32_t g_crc[256];
static uint32_t crc(uint32_t c, const uint8_t *b, size_t n)
{
    size_t i;
    if (!g_crc[1])
        for (i = 0; i < 256; i++) {
            uint32_t v = (uint32_t)i;
            int k;
            for (k = 0; k < 8; k++)
                v = v & 1 ? 0xedb88320u ^ v >> 1 : v >> 1;
            g_crc[i] = v;
        }
    c = ~c;
    for (i = 0; i < n; i++)
        c = g_crc[(c ^ b[i]) & 255] ^ c >> 8;
    return ~c;
}
static void be32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24), p[1] = (uint8_t)(v >> 16), p[2] = (uint8_t)(v >> 8), p[3] = (uint8_t)v; }
static uint32_t rbe32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

static size_t chunk(uint8_t *o, const char *type, const uint8_t *data, size_t n)
{
    be32(o, (uint32_t)n), memcpy(o + 4, type, 4);
    if (n)
        memmove(o + 8, data, n);
    be32(o + 8 + n, crc(0, o + 4, n + 4));
    return n + 12;
}

static int png_write(const char *path, const uint8_t *rgb, int w, int h)
{
    size_t raw = (size_t)h * (1 + 3 * (size_t)w), blocks = raw / 65535 + 1, zn = 2 + raw + 5 * blocks + 4, at = 0, i;
    uint8_t *o = malloc(8 + 25 + 12 + zn + 12), *z, ihdr[13];
    uint32_t a = 1, b = 0;
    int y, ok;
    if (!o)
        return 0;
    memcpy(o, "\x89PNG\r\n\x1a\n", 8);
    be32(ihdr, (uint32_t)w), be32(ihdr + 4, (uint32_t)h), ihdr[8] = 8, ihdr[9] = 2, ihdr[10] = ihdr[11] = ihdr[12] = 0;
    at = 8 + chunk(o + 8, "IHDR", ihdr, 13);
    z = o + at + 8;
    {
        size_t zi = 0, left = raw, row = 1 + 3 * (size_t)w, pos = 0;
        z[zi++] = 0x78, z[zi++] = 0x01;
        while (left) {                                    /* stored blocks; the rows are made as they are copied */
            size_t k = left > 65535 ? 65535 : left;
            z[zi++] = left == k, z[zi++] = (uint8_t)k, z[zi++] = (uint8_t)(k >> 8), z[zi++] = (uint8_t)~k, z[zi++] = (uint8_t)(~k >> 8);
            for (i = 0; i < k; i++, pos++) {
                size_t r = pos / row, c = pos % row;
                uint8_t v = c ? rgb[r * 3 * (size_t)w + c - 1] : 0;
                z[zi++] = v, a = (a + v) % 65521, b = (b + a) % 65521;
            }
            left -= k;
        }
        be32(z + zi, b << 16 | a), zi += 4;
        be32(o + at, (uint32_t)zi), memcpy(o + at + 4, "IDAT", 4), be32(o + at + 8 + zi, crc(0, o + at + 4, zi + 4));
        at += zi + 12;
    }
    at += chunk(o + at, "IEND", NULL, 0);
    (void)y;
    ok = write_file(path, o, at, NULL, 0);
    free(o);
    return ok;
}

static uint8_t *png_read(const char *path, int *w, int *h)   /* RGB, top row first */
{
    size_t n, at = 8, zn = 0, raw, got = 0;
    uint8_t *b = read_file(path, &n), *zd = NULL, *flat = NULL, *rgb = NULL;
    int ch = 0, x, y, ok = 0;
    if (!b || n < 33 || memcmp(b, "\x89PNG\r\n\x1a\n", 8))
        goto done;
    *w = (int)rbe32(b + 16), *h = (int)rbe32(b + 20);
    if (b[24] != 8 || (b[25] != 2 && b[25] != 6) || b[28] || *w <= 0 || *h <= 0 || *w > 16384 || *h > 16384)
        goto done;
    ch = b[25] == 6 ? 4 : 3;
    if ((zd = malloc(n)) == NULL)
        goto done;
    while (at + 12 <= n) {
        size_t k = rbe32(b + at);
        if (k > n - at - 12)
            break;
        if (!memcmp(b + at + 4, "IDAT", 4))
            memcpy(zd + zn, b + at + 8, k), zn += k;
        if (!memcmp(b + at + 4, "IEND", 4))
            break;
        at += k + 12;
    }
    raw = (size_t)*h * (1 + (size_t)ch * *w);
    if (zn < 6 || (flat = malloc(raw + 1)) == NULL || !demo_inflate(zd + 2, zn - 2, flat, raw, &got) || got != raw || (rgb = malloc((size_t)*w * *h * 3)) == NULL)
        goto done;
    for (y = 0; y < *h; y++) {                            /* unfilter in place */
        uint8_t *r = flat + (size_t)y * (1 + (size_t)ch * *w), *cur = r + 1, *up = y ? r - (size_t)ch * *w : NULL;
        int f = r[0];
        size_t i, len = (size_t)ch * *w;
        if (f > 4)
            goto done;
        for (i = 0; i < len; i++) {
            int a = i >= (size_t)ch ? cur[i - ch] : 0, u = up ? up[i] : 0, c = up && i >= (size_t)ch ? up[i - ch] : 0;
            int p = a + u - c, pa = abs(p - a), pb = abs(p - u), pc = abs(p - c);
            cur[i] = (uint8_t)(cur[i] + (f == 1 ? a : f == 2 ? u : f == 3 ? (a + u) / 2 : f == 4 ? (pa <= pb && pa <= pc ? a : pb <= pc ? u : c) : 0));
        }
        for (x = 0; x < *w; x++)
            memcpy(rgb + ((size_t)y * *w + x) * 3, cur + (size_t)x * ch, 3);
    }
    ok = 1;
done:
    free(b), free(zd), free(flat);
    if (!ok)
        free(rgb), rgb = NULL;
    return rgb;
}

/* ---- one picture ---- */
static int upscale(const char *exe_dir, const uint8_t *rgb, int w, int h, int text, uint8_t **big)   /* 4 x, edges as if the picture repeats */
{
    char in[400], up[400], cmd[1400];
    int pad = w / 4 < h / 4 ? w / 4 : h / 4, cw, ch, x, y, bw = 0, bh = 0, ok = 0;
    uint8_t *canvas, *res;
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    pad = pad > 32 ? 32 : pad < 4 ? 4 : pad;
    cw = w + 2 * pad, ch = h + 2 * pad;
    if ((canvas = malloc((size_t)cw * ch * 3)) == NULL)
        return 0;
    for (y = 0; y < ch; y++)
        for (x = 0; x < cw; x++)
            memcpy(canvas + ((size_t)y * cw + x) * 3, rgb + ((size_t)((y - pad + h) % h) * w + (x - pad + w) % w) * 3, 3);
    snprintf(in, sizeof in, "%s\\in.png", g_work), snprintf(up, sizeof up, "%s\\up.png", g_work);
    DeleteFileA(up);
    make_dirs(in);
    ok = png_write(in, canvas, cw, ch);
    free(canvas);
    if (!ok)
        return 0;
    snprintf(cmd, sizeof cmd, "\"%s\\" TOOL_EXE "\" -i \"%s\" -o \"%s\" -n %s -s 4 -m \"%s\"", exe_dir, in, up, text ? TEXT_MODEL : "HDCube", g_models);
    memset(&si, 0, sizeof si), si.cb = sizeof si;
    if (!g_job && (g_job = CreateJobObjectA(NULL, NULL)) != NULL) {   /* the upscaler ends with the program, however that ends */
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION li;
        memset(&li, 0, sizeof li);
        li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(g_job, JobObjectExtendedLimitInformation, &li, sizeof li);
    }
    if (!CreateProcessA(NULL, cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS | CREATE_SUSPENDED, NULL, exe_dir, &si, &pi))
        return 0;
    if (g_job)
        AssignProcessToJobObject(g_job, pi.hProcess);
    ResumeThread(pi.hThread);
    for (ok = 0, x = 0; x < LIMIT_MS / 100; x++) {
        if (WaitForSingleObject(pi.hProcess, 100) == WAIT_OBJECT_0) {
            DWORD code = 1;
            ok = GetExitCodeProcess(pi.hProcess, &code) && code == 0;
            break;
        }
        if (g_quit)
            break;
    }
    if (x >= LIMIT_MS / 100 || g_quit)
        TerminateProcess(pi.hProcess, 1), WaitForSingleObject(pi.hProcess, 5000), ok = 0;
    CloseHandle(pi.hThread), CloseHandle(pi.hProcess);
    if (!ok || (res = png_read(up, &bw, &bh)) == NULL)
        return 0;
    if (bw != 4 * cw || bh != 4 * ch) {
        free(res);
        return 0;
    }
    if ((*big = malloc((size_t)16 * w * h * 3)) == NULL) {
        free(res);
        return 0;
    }
    for (y = 0; y < 4 * h; y++)
        memcpy(*big + (size_t)y * 4 * w * 3, res + ((size_t)(y + 4 * pad) * bw + 4 * pad) * 3, (size_t)4 * w * 3);
    free(res);
    return 1;
}

static int one_picture(const char *exe_dir, const uint8_t *file, size_t n, int text, const char *out)
{
    n2d_image im;
    uint8_t *rgb, *big = NULL, *o;
    int w, h, f, ow, oh, x, y, alpha = 0, ok = 0;
    size_t i, bpp;
    if (n < 18 || !n2d_tga(file, n, &im))
        return 0;
    w = im.w, h = im.h;
    if (file[16] == 32)
        for (i = 0; i < (size_t)w * h && !alpha; i++)
            alpha = im.rgba[i * 4 + 3] < 255;
    if ((rgb = malloc((size_t)w * h * 3)) == NULL) {
        free(im.rgba);
        return 0;
    }
    for (i = 0; i < (size_t)w * h; i++)
        memcpy(rgb + i * 3, im.rgba + i * 4, 3);
    if (upscale(exe_dir, rgb, w, h, text, &big)) {
        f = w <= 256 && h <= 256 ? 4 : 2;                 /* at most 2048 wide or high */
        ow = w * f, oh = h * f, bpp = alpha ? 4 : 3;
        if ((o = malloc(18 + (size_t)ow * oh * bpp)) != NULL) {
            memset(o, 0, 18);
            o[2] = 2, o[12] = (uint8_t)ow, o[13] = (uint8_t)(ow >> 8), o[14] = (uint8_t)oh, o[15] = (uint8_t)(oh >> 8);
            o[16] = (uint8_t)(bpp * 8), o[17] = (uint8_t)(0x20 | (alpha ? 8 : 0));
            for (y = 0; y < oh; y++)
                for (x = 0; x < ow; x++) {
                    uint8_t *d = o + 18 + ((size_t)y * ow + x) * bpp;
                    const uint8_t *k = rgb + ((size_t)(y / f) * w + x / f) * 3;
                    int c, v[3] = {0, 0, 0};
                    if (f == 4)
                        for (c = 0; c < 3; c++)
                            v[c] = big[((size_t)y * 4 * w + x) * 3 + c];
                    else                                  /* 4 x made, 2 x kept: the mean of four */
                        for (c = 0; c < 3; c++)
                            v[c] = (big[((size_t)2 * y * 4 * w + 2 * x) * 3 + c] + big[((size_t)2 * y * 4 * w + 2 * x + 1) * 3 + c] +
                                    big[((size_t)(2 * y + 1) * 4 * w + 2 * x) * 3 + c] + big[((size_t)(2 * y + 1) * 4 * w + 2 * x + 1) * 3 + c] + 2) / 4;
                    if (!k[0] && !k[1] && !k[2])          /* black stays the colour key, nothing else turns black */
                        v[0] = v[1] = v[2] = 0;
                    else
                        for (c = 0; c < 3; c++)
                            v[c] = v[c] < 1 ? 1 : v[c];
                    d[0] = (uint8_t)v[2], d[1] = (uint8_t)v[1], d[2] = (uint8_t)v[0];
                    if (alpha) {                          /* the original's alpha, between its texels */
                        float sx = (x + 0.5f) / f - 0.5f, sy = (y + 0.5f) / f - 0.5f, fx, fy;
                        int x0 = sx < 0 ? 0 : (int)sx, y0 = sy < 0 ? 0 : (int)sy, x1 = x0 + 1 < w ? x0 + 1 : x0, y1 = y0 + 1 < h ? y0 + 1 : y0;
                        fx = sx - x0, fy = sy - y0, fx = fx < 0 ? 0 : fx, fy = fy < 0 ? 0 : fy;
#define A(xx, yy) im.rgba[((size_t)(yy) * w + (xx)) * 4 + 3]
                        d[3] = (uint8_t)((A(x0, y0) * (1 - fx) + A(x1, y0) * fx) * (1 - fy) + (A(x0, y1) * (1 - fx) + A(x1, y1) * fx) * fy + 0.5f);
#undef A
                    }
                }
            make_dirs(out);
            ok = write_file(out, o, 18 + (size_t)ow * oh * bpp, NULL, 0);
            free(o);
        }
        free(big);
    }
    free(rgb), free(im.rgba);
    return ok;
}

/* ---- all archives Textures\Textures.SYN under the game's folder ---- */
typedef struct { char syn[400], rel[200]; } archive;
static archive *g_arch;
static int g_narch;

static void find_archives(const char *dir, const char *rel, int depth)
{
    char pat[420];
    WIN32_FIND_DATAA fd;
    HANDLE h;
    snprintf(pat, sizeof pat, "%s\\*", dir);
    if (depth > 4 || (h = FindFirstFileA(pat, &fd)) == INVALID_HANDLE_VALUE)
        return;
    do {
        char sub[420], subrel[200];
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == '.')
            continue;
        snprintf(sub, sizeof sub, "%s\\%s", dir, fd.cFileName);
        if (!_stricmp(fd.cFileName, "Textures") && rel[0]) {
            archive *a;
            char syn[440];
            snprintf(syn, sizeof syn, "%s\\Textures.SYN", sub);
            if (there(syn) && (a = realloc(g_arch, sizeof *a * (size_t)(g_narch + 1))) != NULL) {
                g_arch = a;
                snprintf(a[g_narch].syn, sizeof a->syn, "%s", syn);
                snprintf(a[g_narch++].rel, sizeof a->rel, "%s", rel);
            }
            continue;
        }
        snprintf(subrel, sizeof subrel, "%s%s%s", rel, rel[0] ? "\\" : "", fd.cFileName);
        find_archives(sub, subrel, depth + 1);
    } while (FindNextFileA(h, &fd));
    FindClose(h);
}

static int entry_out(const archive *a, const uint8_t *e, char *out, size_t room)   /* "" if not a picture */
{
    char name[25], *dot;
    size_t k;
    memcpy(name, e, 24), name[24] = 0;
    dot = strrchr(name, '.');
    if (!dot || _stricmp(dot, ".tga"))
        return 0;
    *dot = 0;
    for (k = 0; name[k]; k++)
        name[k] = (char)toupper((unsigned char)name[k]);
    snprintf(out, room, "%s\\%s\\%s.TGA", g_out, a->rel, name);
    return 1;
}

/* ---- the tracks of N.I.C.E. 1 (n1track.c), if its folder is known: hd\\N1Egypt\\SIGNS.TGA ... as the renderer asks ---- */
static void n1_out(const char *path, char *out, size_t room)
{
    char rel[80], *s;
    size_t k;
    snprintf(rel, sizeof rel, "%s", path);
    if ((s = strstr(rel, "\\Textures\\")) != NULL)
        memmove(s, s + 9, strlen(s + 9) + 1);             /* N1Egypt\\Textures\\signs.TGA -> N1Egypt\\signs.TGA */
    for (k = (s ? (size_t)(s - rel) : 0); rel[k]; k++)
        rel[k] = (char)toupper((unsigned char)rel[k]);
    snprintf(out, room, "%s\\%s", g_out, rel);
}

static void n1_pictures(void)
{
    char path[80], src[80], made[6 * 16 + 1][80], madeout[6 * 16 + 1][600];
    int i, text, nmade = 0, can_text = text_model();
    for (i = 0; !g_quit && n1_picture(i, path, src, &text); i++) {
        char out[600];
        int good = 1, k;
        n1_out(path, out, sizeof out);
        if (!there(out)) {
            for (k = 0; k < nmade && _stricmp(made[k], src); k++)
                ;
            if (k < nmade)                                /* the same N1 file once more: the same picture */
                { make_dirs(out); good = CopyFileA(madeout[k], out, FALSE) != 0; }
            else {
                size_t m;
                uint8_t *pic = n2d_load(path, &m);
                good = pic && one_picture(g_tool, pic, m, text && can_text, out);
                free(pic);
            }
        }
        if (good && nmade < 6 * 16 + 1)
            snprintf(made[nmade], 80, "%s", src), snprintf(madeout[nmade++], 600, "%s", out);
        lock();
        if (good)
            g_hd.done++;
        else if (!g_quit)
            g_hd.failed++;
        unlock();
    }
}

static DWORD WINAPI work(LPVOID root_)
{
    const char *root = root_;
    int i, total = 0;
    paths();
    g_narch = 0;
    find_archives(root, "", 0);
    for (i = 0; i < g_narch; i++) {                       /* count first, from the tables only */
        FILE *f = fopen(g_arch[i].syn, "rb");
        uint8_t head[16], e[32];
        uint32_t k, cnt;
        if (!f)
            continue;
        if (fread(head, 1, 16, f) == 16 && !memcmp(head, "FNYS", 4))
            for (cnt = u32(head + 4), k = 0; k < cnt && fread(e, 1, 32, f) == 32; k++) {
                char out[600];
                total += entry_out(&g_arch[i], e, out, sizeof out);
            }
        fclose(f);
    }
    {
        char path[80], src[80];
        int text;
        for (i = 0; n1_picture(i, path, src, &text); i++)
            total++;
    }
    lock(), g_hd.total = total, g_hd.done = g_hd.failed = 0, unlock();
    if (!total)
        say("No pictures found in the game's folder|Keine Bilder im Spielordner gefunden");
    if (total && make_model())
        for (i = 0; i < g_narch && !g_quit; i++) {
            size_t n;
            uint8_t *s = read_file(g_arch[i].syn, &n);
            uint32_t k, cnt;
            if (!s || n < 16 || memcmp(s, "FNYS", 4)) {
                free(s);
                continue;
            }
            for (cnt = u32(s + 4), k = 0; k < cnt && 16 + 32 * ((size_t)k + 1) <= n && !g_quit; k++) {
                const uint8_t *e = s + 16 + 32 * (size_t)k;
                char out[600];
                int good = 1;
                if (!entry_out(&g_arch[i], e, out, sizeof out))
                    continue;
                if (!there(out)) {
                    size_t off = u32(e + 24), len = u32(e + 28), m;
                    uint8_t *pic = off <= n && len <= n - off ? n2d_unpack(s + off, len, &m) : NULL;
                    good = pic && one_picture(g_tool, pic, m, 0, out);
                    free(pic);
                }
                lock();
                if (good)
                    g_hd.done++;
                else if (!g_quit)
                    g_hd.failed++;
                unlock();
            }
            free(s);
        }
    if (total && !g_quit && make_model())
        n1_pictures();
    lock();
    g_hd.finished = !g_quit && g_hd.total && g_hd.done + g_hd.failed >= g_hd.total;
    g_hd.running = 0;
    unlock();
    free(g_arch), g_arch = NULL, g_narch = 0;
    return 0;
}

void hd_toggle(void)
{
    static char root[300];
    if (g_thread) {
        if (WaitForSingleObject(g_thread, 0) != WAIT_OBJECT_0) {
            InterlockedExchange(&g_quit, 1);              /* stops after the picture in work; that one is lost */
            return;
        }
        CloseHandle(g_thread), g_thread = NULL;
    }
    if (!hd_tool_there())
        return;
    snprintf(root, sizeof root, "%s", n2d_root());
    InterlockedExchange(&g_quit, 0);
    lock();
    memset(&g_hd, 0, sizeof g_hd);
    g_hd.running = 1;
    unlock();
    if ((g_thread = CreateThread(NULL, 0, work, root, 0, NULL)) == NULL)
        lock(), g_hd.running = 0, unlock();
}

void hd_progress(hd_state *s)
{
    lock();
    *s = g_hd;
    unlock();
}

void hd_stop(void)
{
    if (!g_thread)
        return;
    InterlockedExchange(&g_quit, 1);
    WaitForSingleObject(g_thread, 10000);
    CloseHandle(g_thread), g_thread = NULL;
}
