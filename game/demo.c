/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - open reimplementation of N.I.C.E. 2
 * Import of the 1998 demo's cars: zip -> ISO 9660 image -> InstallShield 5 cabinet -> files. Everything is read
 * from the file the player chooses; nothing in it is ever run. All sizes and places in it are distrusted. */
#define _CRT_SECURE_NO_WARNINGS
#define WIN32_LEAN_AND_MEAN
#include "demo.h"
#include <windows.h>
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { uint8_t *b; size_t n; } blob;
static uint32_t u16(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8; }
static uint32_t u32(const uint8_t *p) { return u16(p) | u16(p + 2) << 16; }

/* ---- inflate (RFC 1951) ---- */
typedef struct { const uint8_t *in; size_t n, at; uint32_t bits; int have, bad; } bitsrc;
typedef struct { uint16_t count[16], symbol[288]; } code;

static int bits(bitsrc *s, int n)
{
    uint32_t v;
    while (s->have < n) {
        if (s->at >= s->n) {
            s->bad = 1;
            return 0;
        }
        s->bits |= (uint32_t)s->in[s->at++] << s->have, s->have += 8;
    }
    v = s->bits & ((1u << n) - 1);
    s->bits >>= n, s->have -= n;
    return (int)v;
}

static void code_make(code *c, const uint8_t *length, int n)
{
    uint16_t at[16];
    int i;
    memset(c, 0, sizeof *c);
    for (i = 0; i < n; i++)
        c->count[length[i]]++;
    c->count[0] = 0;
    for (at[0] = at[1] = 0, i = 1; i < 15; i++)
        at[i + 1] = at[i] + c->count[i];
    for (i = 0; i < n; i++)
        if (length[i])
            c->symbol[at[length[i]]++] = (uint16_t)i;
}

static int code_read(bitsrc *s, const code *c)
{
    int v = 0, first = 0, index = 0, l;
    for (l = 1; l < 16 && !s->bad; l++) {
        v |= bits(s, 1);
        if (v - c->count[l] < first)
            return c->symbol[index + v - first];
        index += c->count[l], first = (first + c->count[l]) << 1, v <<= 1;
    }
    s->bad = 1;
    return 0;
}

/* appends to o; room: how much o->b can hold. 1 if the stream is sound */
static int inflate(const uint8_t *in, size_t n, blob *o, size_t room)
{
    static const uint16_t lbase[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
    static const uint8_t lmore[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    static const uint16_t dbase[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
    static const uint8_t order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    bitsrc s = {in, n, 0, 0, 0, 0};
    size_t start = o->n;
    int last = 0, i;
    while (!last && !s.bad) {
        code lit, dist;
        uint8_t length[320] = {0};
        int kind;
        last = bits(&s, 1), kind = bits(&s, 2);
        if (s.bad || kind == 3)
            return 0;
        if (!kind) {
            size_t k;
            s.bits = 0, s.have = 0;
            if (s.n - s.at < 4 || (k = u16(s.in + s.at)) > s.n - s.at - 4 || k > room - o->n)
                return 0;
            memcpy(o->b + o->n, s.in + s.at + 4, k);
            s.at += 4 + k, o->n += k;
            continue;
        }
        if (kind == 1) {
            for (i = 0; i < 288; i++)
                length[i] = (uint8_t)(i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8);
            code_make(&lit, length, 288);
            memset(length, 5, 30);
            code_make(&dist, length, 30);
        } else {
            int nl = bits(&s, 5) + 257, nd = bits(&s, 5) + 1, nc = bits(&s, 4) + 4;
            for (i = 0; i < nc; i++)
                length[order[i]] = (uint8_t)bits(&s, 3);
            code_make(&lit, length, 19);
            memset(length, 0, sizeof length);
            for (i = 0; i < nl + nd && !s.bad;) {
                int v = code_read(&s, &lit), k = 1;
                uint8_t what = (uint8_t)v;
                if (v > 15) {
                    what = v == 16 && i ? length[i - 1] : 0;
                    k = v == 16 ? 3 + bits(&s, 2) : v == 17 ? 3 + bits(&s, 3) : 11 + bits(&s, 7);
                }
                if (i + k > nl + nd)
                    return 0;
                while (k--)
                    length[i++] = what;
            }
            if (nl > 286 || nd > 30)
                return 0;
            code_make(&lit, length, nl);
            code_make(&dist, length + nl, nd);
        }
        for (;;) {
            int v = code_read(&s, &lit), k, d;
            size_t back;
            if (s.bad || v == 256)
                break;
            if (v < 256) {
                if (o->n >= room)
                    return 0;
                o->b[o->n++] = (uint8_t)v;
                continue;
            }
            if ((v -= 257) >= 29)
                return 0;
            k = lbase[v] + bits(&s, lmore[v]), d = code_read(&s, &dist);
            if (s.bad || d >= 30)
                return 0;
            back = dbase[d] + (size_t)bits(&s, d < 4 ? 0 : d / 2 - 1);
            if (s.bad || back > o->n - start || (size_t)k > room - o->n)
                return 0;
            for (; k; k--, o->n++)
                o->b[o->n] = o->b[o->n - back];
        }
    }
    return !s.bad;
}

/* ---- zip and disc image: each returns a part of b, or makes a new block ---- */
static int ends(const char *s, size_t n, const char *with)
{
    size_t k = strlen(with);
    return n >= k && !_strnicmp(s + n - k, with, k);
}

int demo_inflate(const uint8_t *in, size_t n, uint8_t *out, size_t room, size_t *got)
{
    blob o;
    int ok;
    o.b = out, o.n = 0;
    ok = inflate(in, n, &o, room);
    *got = o.n;
    return ok;
}

static blob from_zip(const blob *z)                      /* the largest disc image or cabinet in it */
{
    blob o = {NULL, 0};
    const uint8_t *best = NULL;
    size_t e, at, i, k;
    if (z->n < 22)
        return o;
    for (e = z->n - 22; e && u32(z->b + e) != 0x06054b50 && z->n - e < 66000; e--)
        ;
    if (u32(z->b + e) != 0x06054b50)
        return o;
    for (at = u32(z->b + e + 16), i = u16(z->b + e + 10); i && at + 46 <= z->n && u32(z->b + at) == 0x02014b50; i--) {
        const uint8_t *c = z->b + at;
        const char *name = (const char *)c + 46;
        k = u16(c + 28);
        if (k > z->n - at - 46)
            break;
        if ((ends(name, k, ".iso") || ends(name, k, ".bin") || ends(name, k, ".img") || ends(name, k, "data1.cab")) && (!best || u32(c + 24) > u32(best + 24)))
            best = c;
        at += 46 + k + u16(c + 30) + u16(c + 32);
    }
    if (!best || (at = u32(best + 42)) > z->n || z->n - at < 30)
        return o;
    k = u32(best + 20), e = u32(best + 24);
    at += 30 + (size_t)u16(z->b + at + 26) + u16(z->b + at + 28);
    if (at > z->n || k > z->n - at || e > 0x40000000 || (o.b = malloc(e + 1)) == NULL)
        return o;
    if (u16(best + 10) == 0 && k == e)
        memcpy(o.b, z->b + at, k), o.n = k;
    else if (u16(best + 10) != 8 || !inflate(z->b + at, k, &o, e) || o.n != e)
        free(o.b), o.b = NULL, o.n = 0;
    return o;
}

static blob from_disc(const blob *d)                     /* DATA1.CAB from the main directory */
{
    static const uint8_t sync[12] = {0, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 0};
    blob o = {NULL, 0};
    size_t sector = 2048, skip = 0, left, i, p;
    const uint8_t *v;
    uint32_t dir;
#define SECTOR(k) ((size_t)(k) < d->n / sector ? d->b + (size_t)(k) * sector + skip : NULL)
    if (d->n > 2352 && !memcmp(d->b, sync, 12))
        sector = 2352, skip = d->b[15] == 1 ? 16 : 24;
    if ((v = SECTOR(16)) == NULL || memcmp(v + 1, "CD001", 5))
        return o;
    dir = u32(v + 158), left = u32(v + 166) / 2048;
    for (; left && left < 1000 && (v = SECTOR(dir)) != NULL; left--, dir++)
        for (p = 0; p + 34 < 2048 && v[p] > 33 && p + v[p] <= 2048; p += v[p]) {
            const uint8_t *e = v + p, *s;
            size_t size = u32(e + 10);
            if (e[32] < 9 || 33 + e[32] > e[0] || _strnicmp((const char *)e + 33, "DATA1.CAB", 9))
                continue;
            if (size > d->n || (o.b = malloc(size + 2048)) == NULL)
                return o;
            for (i = 0; i * 2048 < size; i++) {
                if ((s = SECTOR(u32(e + 2) + i)) == NULL) {
                    free(o.b), o.b = NULL;
                    return o;
                }
                memcpy(o.b + i * 2048, s, 2048);
            }
            o.n = size;
            return o;
        }
    return o;
#undef SECTOR
}

/* ---- InstallShield 5 cabinet ---- */
typedef struct { const blob *c; size_t table; uint32_t ndirs, nfiles; } cabinet;

static int cab_open(cabinet *k, const blob *c)
{
    size_t d;
    k->c = c;
    if (c->n < 64 || u32(c->b) != 0x28635349 || (d = u32(c->b + 12)) > c->n || c->n - d < 0x40)
        return 0;
    k->table = d + u32(c->b + d + 12), k->ndirs = u32(c->b + d + 0x1c), k->nfiles = u32(c->b + d + 0x28);
    return k->table < c->n && k->ndirs < 10000 && k->nfiles < 100000 && (c->n - k->table) / 4 > k->ndirs + k->nfiles;
}

static const char *cab_text(const cabinet *k, uint32_t at)
{
    size_t p = k->table + at;
    return p < k->c->n && memchr(k->c->b + p, 0, k->c->n - p) ? (const char *)k->c->b + p : NULL;
}

static const uint8_t *cab_entry(const cabinet *k, uint32_t i, const char **dir, const char **name)
{
    size_t p = k->table + u32(k->c->b + k->table + 4 * (k->ndirs + i));
    const uint8_t *e = k->c->b + p;
    if (p > k->c->n || k->c->n - p < 0x2a || u32(e + 4) >= k->ndirs || (u16(e + 8) & 8))
        return NULL;
    *name = cab_text(k, u32(e));
    *dir = cab_text(k, u32(k->c->b + k->table + 4 * u32(e + 4)));
    return *name && *dir ? e : NULL;
}

static blob cab_file(const cabinet *k, const uint8_t *e)  /* a zero byte behind it */
{
    blob o = {NULL, 0};
    const blob *c = k->c;
    size_t size = u32(e + 10), packed = u32(e + 14), at = u32(e + 0x26), end, n;
    if (size > 0x4000000 || at > c->n || (o.b = calloc(1, size + 1)) == NULL)
        return o;
    if (!(u16(e + 8) & 4)) {
        if (size <= c->n - at)
            memcpy(o.b, c->b + at, o.n = size);
    } else if (packed <= c->n - at)
        for (end = at + packed; at + 2 <= end && o.n < size; at += n) {
            n = u16(c->b + at), at += 2;
            if (n > end - at || !inflate(c->b + at, n, &o, size))
                break;
        }
    if (o.n != size)
        free(o.b), o.b = NULL, o.n = 0;
    return o;
}

/* ---- the cars ---- */
/* Folders of the demo. The last two exist only there and have to drive: what their data lacks (headlights, class,
 * torque scale) was measured on the mesh or follows the final game's cars of that class */
static const struct { const char *dir, *rest; } car[] = {
    {"2cv", NULL}, {"300SL", NULL}, {"500sl", NULL}, {"Cobra", NULL}, {"F50", NULL}, {"Lambo", NULL}, {"Pors", NULL}, {"Viper", NULL}, {"Viper_GT", NULL}, {"bmw", NULL},
    {"corv", NULL}, {"db5", NULL}, {"f40", NULL}, {"fiat", NULL}, {"jag", NULL}, {"lotus", NULL}, {"mcla", NULL}, {"must", NULL}, {"trabbi", NULL},
    {"ford", "#LITS\r\n8.18,5.43,-27,7.5,5.5,19.5,0,0\r\n#KLAS\r\n2\r\n#REFU\r\n80,100,90\r\n"},
    {"vw", "#LITS\r\n5.3125,3.0625,-18.875,6.3,2.75,16.4,0,0\r\n#KLAS\r\n3\r\n#REFU\r\n81,100,100\r\n"},
};
#define UNWRITTEN "the cars cannot be written beside opennice2.exe|die Autos lassen sich nicht neben opennice2.exe speichern"
enum { CARS = sizeof car / sizeof *car };

static int put(const char *to, const char *path, const void *b, size_t n)     /* makes the folders on the way */
{
    char p[520];
    FILE *f;
    size_t i = strlen(to);
    int ok;
    if (snprintf(p, sizeof p, "%s\\%s", to, path) >= (int)sizeof p)
        return 0;
    CreateDirectoryA(to, NULL);
    for (i++; p[i]; i++)
        if (p[i] == '\\')
            p[i] = 0, CreateDirectoryA(p, NULL), p[i] = '\\';
    if ((f = fopen(p, "wb")) == NULL)
        return 0;
    ok = fwrite(b, 1, n, f) == n;
    return !fclose(f) && ok;
}

static int harmless(const char *s)                       /* letters, digits and single dots only */
{
    for (; *s; s++)
        if (!isalnum((unsigned char)*s) && !strchr("_-\\&", *s) && !(*s == '.' && s[1] != '.' && s[1] && s[1] != '\\'))
            return 0;
    return 1;
}

static const char *car_name(const blob *db, int id)      /* the front end's table: id, 1, 2, 2, name */
{
    uint8_t key[16] = {0};
    size_t i;
    key[0] = (uint8_t)id, key[4] = 1, key[8] = key[12] = 2;
    for (i = 0; db->n > 80 && i < db->n - 80; i++)
        if (!memcmp(db->b + i, key, 16) && isalnum(db->b[i + 16]) && memchr(db->b + i + 16, 0, 47))
            return (const char *)db->b + i + 16;
    return NULL;
}

static int car_text(const char *to, int c, const char *list, const blob *db)  /* <car>.txt like the final game's */
{
    char o[4000], path[64], line[300];
    const char *p, *name = NULL;
    int n = 0, in = 0, skip = 0;
    snprintf(path, sizeof path, "Autos\\%s\\%s.txt", car[c].dir, car[c].dir);
    for (p = list; *p && n < 3000; p += strcspn(p, "\n"), p += *p == '\n') {
        size_t i, k = 0, all = strcspn(p, "\r\n");
        for (i = 0; i < all && k < sizeof line - 1; i++)
            if (p[i] != '"')
                line[k++] = p[i];
        line[k] = 0;
        if (*line == '!') {
            size_t l = strlen(car[c].dir);
            if ((in = !_strnicmp(line + 1, car[c].dir, l) && line[1 + l] == ',') != 0) {
                name = car_name(db, atoi(line + 2 + l));
                n += snprintf(o + n, 200, "!%s,%.47s\r\n", car[c].dir, name ? name : car[c].dir);
            }
            continue;
        }
        if (*line == '#')
            skip = !strncmp(line, "#LITS", 5);
        if (in && *line && !skip)
            n += !_stricmp(car[c].dir, "vw") && !strncmp(line, "35,2,", 5) ? snprintf(o + n, 320, "28,%s\r\n", line + 3) : snprintf(o + n, 320, "%s\r\n", line);
    }
    if (!n)                                              /* this one is not in the demo's list */
        n = snprintf(o, sizeof o, "!lotus,LOTUS\r\n#REIF\r\n0,0,0,0,0,R_LOTUS,0\r\n#TEXT\r\nlotus2\r\n");
    if (car[c].rest)
        n += snprintf(o + n, 200, "%s", car[c].rest);
    return put(to, path, o, (size_t)n);
}

int demo_there(const char *folder)                       /* the last file an import writes */
{
    char p[520];
    snprintf(p, sizeof p, "%s\\Autos\\vw\\vw.txt", folder);
    return GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES;
}

static const char *cab_import(const blob *c, const char *to)
{
    cabinet k;
    blob list = {NULL, 0}, db = {NULL, 0};
    const char *bad = NULL, *dir, *name;
    int had[CARS] = {0}, i;
    uint32_t f;
    if (!cab_open(&k, c))
        return "DATA1.CAB is missing or of another kind|DATA1.CAB fehlt oder hat ein anderes Format";
    for (f = 0; f < k.nfiles && !bad; f++) {
        const uint8_t *e = cab_entry(&k, f, &dir, &name);
        char path[260];
        blob b;
        if (!e)
            continue;
        if (!_stricmp(name, "autos.txt") && !list.b)
            list = cab_file(&k, e);
        if (!_stricmp(name, "nice_2.dat") && !db.b)
            db = cab_file(&k, e);
        if (_strnicmp(dir, "Autos\\", 6))
            continue;
        for (i = 0; i < CARS; i++) {
            size_t l = strlen(car[i].dir);
            if (!_strnicmp(dir + 6, car[i].dir, l) && (!dir[6 + l] || dir[6 + l] == '\\'))
                break;
        }
        if (i == CARS || ends(dir, strlen(dir), "\\256col"))
            continue;
        if (snprintf(path, sizeof path, "%s\\%s", dir, name) >= (int)sizeof path || !harmless(path))
            continue;
        b = cab_file(&k, e);
        if (!b.b)
            bad = "the file is damaged|die Datei ist besch\xe4" "digt";
        else if (!put(to, path, b.b, b.n))
            bad = UNWRITTEN;
        had[i] += ends(name, strlen(name), ".oif");
        free(b.b);
    }
    for (i = 0; i < CARS && !bad; i++)
        if (!list.b || !db.b || had[i] < 2)
            bad = "this is not the N.I.C.E. 2 demo of April 1998|das ist nicht die N.I.C.E.-2-Demo von April 1998";
    for (i = 0; i < CARS && !bad; i++)
        if (!car_text(to, i, (const char *)list.b, &db))
            bad = UNWRITTEN;
    free(list.b), free(db.b);
    return bad;
}

const char *demo_import(const char *file, const char *to)
{
    const char *bad = NULL;
    blob b = {NULL, 0}, next;
    FILE *f = fopen(file, "rb");
    long long n;
    int i;
    if (!f)
        return "the file cannot be opened|die Datei l\xe4sst sich nicht \xf6" "ffnen";
    _fseeki64(f, 0, SEEK_END), n = _ftelli64(f), _fseeki64(f, 0, SEEK_SET);
    if (n < 64 || n > 900000000 || (b.b = malloc((size_t)n)) == NULL || fread(b.b, 1, b.n = (size_t)n, f) != (size_t)n)
        bad = "the file cannot be read|die Datei l\xe4sst sich nicht lesen";
    fclose(f);
    for (i = 0; i < 2 && !bad && u32(b.b) != 0x28635349; i++) {              /* unpack until it is the cabinet */
        next = u32(b.b) == 0x04034b50 ? from_zip(&b) : from_disc(&b);
        free(b.b);
        b = next;
        if (!b.b || b.n < 64)
            bad = "there is no disc image of the demo in it|darin ist kein CD-Abbild der Demo";
    }
    if (!bad)
        bad = cab_import(&b, to);
    free(b.b);
    return bad;
}
