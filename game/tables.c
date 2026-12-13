/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - reader for nice_2.dat, the counterpart of tools/std_menus.py; only the tables are kept. */
#define _CRT_SECURE_NO_WARNINGS
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "data.h"
#include "tables.h"

typedef struct { char name[40]; int at, size, type; } column;
typedef struct { char name[32]; int nrows, rowsize, ncol, nimage; column col[60]; const uint8_t *image; } table;

static table g_table[40];
static int g_ntable;

static uint32_t u16(const uint8_t *b) { return b[0] | b[1] << 8; }
static uint32_t u32(const uint8_t *b) { return u16(b) | u16(b + 2) << 16; }

static uint8_t *unlzw(const uint8_t *s, size_t n, size_t *size)      /* 0x492460 */
{
    static uint16_t prefix[0x4000];
    static uint8_t suffix[0x4000], stack[0x4002];
    size_t room = 1 << 22, have = 0, pos = 0;
    uint8_t *out = malloc(room);
    uint32_t buf = 0;
    int bits = 0, width = 9, most = 0x1ff, next = 0x102, prev = -1, first = 0;
    while (out && pos < n + 8) {
        int code, c, k = 0;
        for (; bits <= 24; bits += 8)
            buf |= (uint32_t)(pos < n ? s[pos] : 0xff) << (24 - bits), pos++;
        code = (int)(buf >> (32 - width)), buf <<= width, bits -= width;
        if (code == 0x101) {
            *size = have;
            return out;
        }
        if (have + 0x4002 > room) {
            uint8_t *more = realloc(out, room *= 2);
            if (!more)
                break;
            out = more;
        }
        if (prev < 0) {                                  /* the first one after a reset is a plain byte */
            if (code > 0xff)
                break;
            out[have++] = (uint8_t)code, prev = first = code;
            continue;
        }
        if (code == 0x100) {
            width = 9, most = 0x1ff, next = 0x102, prev = -1;
            continue;
        }
        c = code;
        if (code >= next)
            stack[k++] = (uint8_t)first, c = prev;
        while (c > 0xff && k < 0x4000)
            stack[k++] = suffix[c], c = prefix[c];
        stack[k++] = (uint8_t)c, first = c;
        while (k)
            out[have++] = stack[--k];
        if (next <= most) {
            prefix[next] = (uint16_t)prev, suffix[next] = (uint8_t)first, next++;
            if (next == most && width < 14)
                width++, most = (1 << width) - 1;
        }
        prev = code;
    }
    free(out);
    return NULL;
}

static int parse(const uint8_t *d, size_t n)
{
    static const char tag[] = "\x0e" "DLE-Project v3";
    const uint8_t *end = d + n, *p = d + 15, **text = NULL, *rec, *q;
    uint32_t names, strings, bytes, i, all;
    struct { int table, image; } blob[160];
    int nblob = 0, good = 0;
    if (n < 35 || memcmp(d, tag, 15))
        return 0;
    names = u32(p + 8), strings = u32(p + 12), bytes = u32(p + 16), p += 20, all = names + strings;
    if (names > 100000 || strings > 1000000 || (text = malloc(sizeof *text * (all + 1))) == NULL)
        return 0;
    for (i = 0; i < all; i++) {
        if (end - p < 2 || (size_t)(end - p - 2) < u16(p))
            goto out;
        text[i] = p, p += 2 + u16(p);
    }
    if ((size_t)(end - p) < bytes)
        goto out;
    for (rec = p, q = p + bytes; rec + 6 <= q; rec += 6) {
        uint32_t k = u16(rec), v = u32(rec + 2);
        char key[40], val[40];
        table *t = g_ntable ? &g_table[g_ntable - 1] : NULL;
        if (k >= names || v >= strings)
            goto out;
        snprintf(key, sizeof key, "%.*s", (int)u16(text[k]), (const char *)text[k] + 2);
        if (strncmp(key, "tbl.", 4) && strncmp(key, "prop.", 5) && strcmp(key, "(blob)"))
            continue;
        snprintf(val, sizeof val, "%.*s", (int)u16(text[names + v]), (const char *)text[names + v] + 2);
        if (!strcmp(key, "tbl.Name")) {
            if (g_ntable == 40)
                goto out;
            t = &g_table[g_ntable++], memset(t, 0, sizeof *t);
            snprintf(t->name, sizeof t->name, "%s", val);
        } else if (!t)
            continue;
        else if (!strcmp(key, "tbl.m_nRecords"))
            t->nrows = atoi(val);
        else if (!strcmp(key, "tbl.m_nRecordSize"))
            t->rowsize = atoi(val);
        else if (!strcmp(key, "prop.m_sName")) {
            if (t->ncol == 60)
                goto out;
            snprintf(t->col[t->ncol++].name, sizeof t->col[0].name, "%s", val);
        } else if (t->ncol && !strncmp(key, "prop.", 5)) {
            column *c = &t->col[t->ncol - 1];
            *(strstr(key, "Offset") ? &c->at : strstr(key, "Size") ? &c->size : &c->type) = atoi(val);
        } else if (!strcmp(key, "(blob)")) {
            if (nblob == 160)
                goto out;
            blob[nblob].table = g_ntable - 1, blob[nblob++].image = !strcmp(val, "tbl.m_Image");
        }
    }
    for (p = q, i = 0; (int)i + 1 < nblob; i += 2) {     /* pairs: name, size */
        uint32_t size;
        table *t = &g_table[blob[i].table];
        if (end - p < 4 || (size = u32(p)) > (size_t)(end - p - 4))
            goto out;
        if (blob[i].image)
            t->image = p + 4, t->nimage = (int)size;
        p += 4 + size;
    }
    good = g_ntable > 0;
out:
    free((void *)text);
    return good;
}

int tables_load(const char *dir)
{
    static uint8_t *kept;
    char path[300];
    size_t n, size;
    uint8_t *raw;
    g_ntable = 0, free(kept), kept = NULL;
    snprintf(path, sizeof path, "%s\\nice_2.dat", dir);
    if ((raw = n2d_load_file(path, &n)) == NULL)
        return 0;
    if (n > 15 && !memcmp(raw, "\x0e" "DLE-Project v4", 15))
        kept = unlzw(raw + 15, n - 15, &size), free(raw);
    else
        kept = raw, size = n;
    if (!kept || !parse(kept, size))
        g_ntable = 0;
    return g_ntable > 0;
}

static const table *find(const char *name)
{
    int i;
    for (i = 0; i < g_ntable; i++)
        if (!strcmp(g_table[i].name, name))
            return &g_table[i];
    return NULL;
}

int table_rows(const char *name) { const table *t = find(name); return t ? t->nrows : 0; }

void table_text(const char *name, int row, const char *col, char *out, int size)
{
    const table *t = find(name);
    int i;
    out[0] = 0;
    for (i = 0; t && row >= 0 && row < t->nrows && i < t->ncol; i++)
        if (!strcmp(t->col[i].name, col)) {
            const column *c = &t->col[i];
            int at = row * t->rowsize + c->at, len = c->size < size - 1 ? c->size : size - 1;
            if (c->type == 10 && at >= 0 && c->size >= 0 && at + c->size <= t->nimage)
                snprintf(out, (size_t)size, "%.*s", len, (const char *)t->image + at);
            if (out[0] == '|' && strcmp(name, "GERMAN")) {           /* |n|: row n of the language table */
                char n[12];
                snprintf(n, sizeof n, "%d", atoi(out + 1));
                table_text("GERMAN", table_find("GERMAN", "Index", n), "AusgabeText", out, size);
            }
            return;
        }
}

double table_number(const char *name, int row, const char *col)
{
    char s[40], *c;
    table_text(name, row, col, s, sizeof s);
    if ((c = strchr(s, ',')) != NULL)
        *c = '.';
    return atof(s);
}

int table_find(const char *name, const char *col, const char *value)
{
    char s[80];
    int i, n = table_rows(name);
    for (i = 0; i < n; i++) {
        table_text(name, i, col, s, sizeof s);
        if (!_stricmp(s, value))
            return i;
    }
    return -1;
}
