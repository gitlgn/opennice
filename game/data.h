/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - open reimplementation of N.I.C.E. 2
 * Readers for the original game files (formats: docs/formats.md). */
#ifndef N2_DATA_H
#define N2_DATA_H
#include <stdint.h>
#include <stddef.h>

/* ---- files: <dir>\<last folder>.SYN first, then the loose file, like the game ---- */
void n2d_set_root(const char *game_dir);
void n2d_set_extra(const char *dir);      /* the imported demo: more files under Autos, "" = none */
const char *n2d_extra(void);
/* contents (unpacked, one extra 0 byte at the end) or NULL; free() it */
uint8_t *n2d_load(const char *path, size_t *size);
uint8_t *n2d_load_packed(const char *path, size_t *size); /* as it lies in the original, alps4.c not asked */
uint8_t *n2d_load_file(const char *real_path, size_t *size);   /* any file, !SSM unpacked */
uint8_t *n2d_unpack(const uint8_t *b, size_t n, size_t *size);   /* a copy of an entry of a .SYN, !SSM unpacked */
const char *n2d_root(void);

/* ---- images ---- */
typedef struct { int w, h, keyed; uint8_t *rgba; } n2d_image;  /* top row first */
int n2d_tga(const uint8_t *b, size_t n, n2d_image *out);       /* black = transparent; 32-bit files: their own alpha */

/* ---- meshes ---- */
typedef struct { int vert; float u, v; } n2d_corner;
typedef struct { uint16_t flags, color; int tex, n; float a, b; float normal[3]; n2d_corner c[12]; } n2d_poly;
typedef struct { char name[33]; } n2d_name;
typedef struct {
    int nverts, npolys, ntex;
    float (*pos)[3], (*normal)[3];       /* normals: area-weighted vertex normals */
    n2d_poly *poly;
    n2d_name *tex;
} n2d_mesh;
n2d_mesh *n2d_mesh_load(const char *path);
void n2d_mesh_free(n2d_mesh *m);
void n2d_mesh_normals(n2d_mesh *m);      /* after its corners have moved */

/* ---- tracks ---- */
typedef struct { float pos[3], light; } n2d_vert;
/* The name of a level: R for the first letter = the other way round, -m behind it = mirrored. Cuts the -m off; was it there? */
int n2d_unmirror(char *level);
typedef struct { float pos[3], line, dist, mat[9]; } n2d_road;
typedef struct { float pos[3], scale, rot[9]; int shadow, obi; } n2d_object;
typedef struct {
    int nverts, nfaces, nroad, nobjects, nshadow, ntex, nobi;
    n2d_vert *vert; n2d_poly *face; n2d_road *road; n2d_object *object; float *shadow;
    n2d_name *tex, *obi;
    int mirrored, swapped;               /* everything is at -x already; swapped: mirrored or reversed, not both */
} n2d_level;
n2d_level *n2d_level_load(const char *track, const char *level);
void n2d_level_free(n2d_level *l);

/* ---- cars ---- */
typedef struct {
    char dir[32], wheel_mesh[33], title[48];
    float track_front, track_rear, z_front, z_rear, radius, wheel_y;
    float lights[6];                     /* #LITS: tail lights x, y, z, headlights x, y, z (both sides) */
    int npaints; n2d_name paint[32];     /* N2's cars have 8 (the engine keeps 10), N.I.C.E. 1's up to 24 */
    int klass;                           /* the original races cars of one class against each other */
    float hp, top, mass, brake, grip;    /* out of its own values, as AutoDB has them (docs/formats.md); top in km/h */
    int gears;
} n2d_car;
int n2d_car_load(const char *code, n2d_car *out);
/* many cars had other names and paints in the demo; a driver's paint from OLD_PAINT on means that look (only cars
 * that have one: they have 8 paints; for the others, such as N.I.C.E. 1's, every number is a paint of their own) */
enum { OLD_PAINT = 16 };
const char *n2d_old_car(const char *code);               /* the demo's folder of this car or NULL */

/* ---- replays ---- */
typedef struct { float rot[9], pos[3], wheel[4][2], steer, brake, rpm, throttle, slip; } n2d_pose;  /* rot: local axes as rows */
typedef struct { float time, p[4][3], dark[4]; } n2d_skid;       /* one quad of a tyre mark */
typedef struct { float time, life, pos[3], vel[3], angle, spin, size; uint16_t color; } n2d_cloud;
typedef struct { float alpha, size, pos[3], prev[3]; } n2d_spark;
/* what the weapons leave in the world; slot: the same thing keeps it from frame to frame. size: age for oil and nails (they
 * spread), picture 0 .. 16 for explosions, age for lightning and beams; car: whom lightning and beams are about, or -1 */
enum { SHOT_OIL, SHOT_NAILS, SHOT_TRACER, SHOT_ROCKET, SHOT_MINE, SHOT_GRENADE, SHOT_BOOM, SHOT_LIGHTNING, SHOT_BEAM, SHOT_BALLS, SHOTS };
typedef struct { int kind, slot, car; float size, pos[3], rot[9]; } n2d_shot;
typedef struct { float t0, t1, p0[3], p1[3], r0[9], r1[9]; } n2d_cut;   /* TV camera shot */
typedef struct { char car[15]; int paint; char name[20]; } n2d_driver;
/* channel -1: plays once at pos; else the car's channel starts to repeat the sound, or ends (sound -1) */
typedef struct { float time, range, volume, pos[3]; int sound, channel, car; } n2d_noise;
/* the original's dents (0x427b80): the corners of a car's body from this frame on; the first entry of a car is the whole car */
typedef struct { int frame, car, first, n; } n2d_dent;
typedef struct {
    char track[17], level[17];
    int sky;                             /* conditions + 1 of a race saved by this program, 0 = not known */
    int ncars, nframes, rate;            /* frames per second; 0 = 15, as in the original's files */
    n2d_driver driver[16];
    uint32_t *tick;                      /* [nframes] */
    n2d_pose *pose;                      /* [nframes][ncars] */
    int nskids, nclouds, ncuts, nsparks, nnoises;
    n2d_noise *noise;
    n2d_skid *skid;                      /* these in order of time (seconds = tick / rate) */
    n2d_cloud *cloud;
    n2d_cut *cut;
    int nshots; n2d_shot *shot; int *shot_at;        /* as the sparks; NULL in recordings from files */
    int ndents, ncorners; n2d_dent *dent; float (*corner)[4];        /* x, y, z, light */
    n2d_spark *spark; int *spark_at;     /* sparks of frame f: spark_at[f] .. spark_at[f + 1] - 1 */
} n2d_replay;
n2d_replay *n2d_replay_load(const uint8_t *b, size_t n);
/* the program's own files (.n2r) keep all of a race, with 60 frames a second, weapons and weather */
int n2d_replay_save(const char *file, const n2d_replay *r);
int n2d_replay_head(const char *file, char level[17], int *seconds, char name[20]);        /* name of driver 0 */
void n2d_replay_free(n2d_replay *r);
#endif
