/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - open reimplementation of N.I.C.E. 2
 * Drawing interface. draw_d3d11.c is the only file that knows the graphics API.
 * World space as in the game: Y up, left-handed, row vectors (world = local * matrix). */
#ifndef N2_DRAW_H
#define N2_DRAW_H
#include <stdint.h>

/* light of a vertex, as the original computes it (docs/formats.md "Face lighting"):
 *   a * L + b, saturated at 1, with L by kind */
enum {
    DRAW_FLAT,       /* sun on the face normal, 30 % from behind (terrain faces) */
    DRAW_BAKED,      /* L = the stored vertex light */
    DRAW_SMOOTH,     /* clamped sun on the vertex normal times the stored light (objects, cars) */
    DRAW_FLAT_OBJECT, /* sun on the face normal, 10 % from behind, times the stored light */
    DRAW_BILLBOARD,  /* upright picture turned to the eye: pos = foot, normal = offset (right, up, away); stored light */
    DRAW_FIGURE      /* people cut out of one sheet: light like a billboard's, only a little less from behind */
};
enum { SHINE_NONE, SHINE_GLOSS /* sun highlight */, SHINE_REFLECT /* and the reflection picture */,
       SHINE_LAMP /* fully lit at night */, SHINE_PAVED = -2 /* gets shiny when wet */, SHINE_SOIL = -1 /* only dark */, SHINE_ROCK = -3 };
typedef struct { float pos[3], normal[3], uv[2], color[3], a, b, light, kind, shine; } draw_vertex;

typedef struct draw_mesh draw_mesh;
typedef struct { int tex, first, count; } draw_part;     /* triangle list; tex -1 = untextured */

#define DRAW_LAMPS 8
#define DRAW_SUNS 4                                      /* shadow maps of the sun, each wider than the one before */
#define DRAW_FLASHES 8
#define DRAW_BEAMS 4                                     /* of the first lamps */
typedef struct {
    float eye[3], right[3], up[3], fwd[3];
    float tan_y;                                         /* half picture height at distance 1 */
    float znear, zfar;
    float sun[3], sun_scale, ambient;
    float fog_density, fog_color[3];                     /* density 0 = off; what is left of the picture: (1 - density * (distance - 15))^3 */
    float tint[3];                                       /* colour of all light */
    float sky[3];                                        /* brightness of the sky picture */
    float wind, time;                                    /* billboards with color = how far they sway, phase, 0 and grass move; 0 = calm */
    int grain;                                           /* fine surface on the ground (shine below 0) */
    int night;                                           /* sun and stored light at 10 %, no gloss, headlights on */
    float shade;                                         /* how much of the sun a shadow takes away, 0 .. 1 */
    int nlamps;
    struct { float pos[3], right[3], up[3], fwd[3]; } lamp[DRAW_LAMPS];   /* cars with headlights */
    /* the air (draw_air): 0 = as in 1998 */
    int air;
    float shafts, cones, haze, haze_color[3];            /* light of the sun and of the lamps in it; haze: what a unit of way takes */
    float room[3];                                       /* light in the room (volumetric): how much more where the way is mostly in shade (0 = as before), seen from the side, density */
    int nflashes;
    struct { float pos[3], reach, color[3], clear /* 1 = not seen in the air */; } flash[DRAW_FLASHES];        /* explosions, weapons, brake lights: shine on all around */
    float eye_open;                                      /* light of the open air for the eye (adapting to the dark); 0 = none */
    float since;                                         /* seconds since the last picture (motion blur); 0 = a cut, nothing is carried over */
} draw_view;

int  draw_init(void *hwnd, int w, int h, int samples);   /* hwnd NULL = picture only */
void draw_quit(void);
void draw_resize(int w, int h);
void draw_scale(float s);                                /* render size / window size */
int  draw_texture(const uint8_t *rgba, int w, int h, int keyed);   /* id, -1 = failed */
int  draw_texture_again(int id, const uint8_t *rgba, int w, int h);    /* new picture of the same size; id -1 = a new texture */
draw_mesh *draw_mesh_new(const draw_vertex *v, int nv, const draw_part *p, int np);
void draw_mesh_free(draw_mesh *m);
/* modern light: shadow maps (0 off, 1, 2 finer), dark corners, glow around what is bright; changeable at any time */
void draw_light(int shadows, int corners, int glow);
/* hdr 1: light beyond white, brought back by a soft curve in draw_finish; gloss 0 shine as in 1998, 1, 2 (finer): paint and
 * windows mirror what draw_around has seen */
void draw_paint(int hdr, int gloss);
/* blur 0 off, 1 light, 2 strong: what moves on the screen is smeared along its way; calm 1: the picture is shifted by a fraction
 * of a pixel each time and mixed with the ones before (edges and fine things far away stop flickering), keyed pictures keep
 * their leaves far away. Both follow cars by what draw_mesh_draw was given in the frame before */
void draw_motion(int blur, int calm);
enum { DRAW_HOT = 8 };
void draw_cinema(float sharp, float blur, const float tint[3], float vignette);   /* this picture: film look; sharp distance, blur 0 .. 1, darker corners 0 .. 1 */
void draw_relief(float strength);                       /* light tilted by the pictures' brightness, 0 = off */
void draw_heat_set(int on);                              /* hot air shimmers */
void draw_heat(float ground, float time);                  /* this picture: strength over the far ground (0 .. 1), seconds */
void draw_hot(const float pos[3], float size, float strength);         /* main picture: hot air there (exhausts) */
/* after the shadow maps, before draw_begin: the picture all around a place, for paint and windows. Draw the scene for each
 * face 0 .. 5 that returns 1, then call draw_around_end; gone with draw_around(v, NULL, 0) */
int  draw_around(const draw_view *v, const float at[3], int face);
void draw_around_end(void);
/* before draw_begin, once per frame: draw everything that throws a shadow after each call that returns 1 */
int  draw_cast_sun(const draw_view *v, int map);         /* 0 .. DRAW_SUNS - 1 */
int  draw_cast_lamp(const draw_view *v, int lamp);       /* 0 .. DRAW_BEAMS - 1; without the lamp's own car */
int  draw_cast_roof(const draw_view *v);                 /* from straight above: no rain under what is drawn now */
void draw_cast_end(void);
void draw_begin(const draw_view *v);
/* grass: a tuft of the picture `kind` of four beside each other, lit like the ground under it */
typedef struct { float pos[3], size, normal[3], turn, color[3], light, a, b, baked, kind; } draw_tuft;
typedef struct draw_field draw_field;
draw_field *draw_field_new(const draw_tuft *t, int n);
void draw_field_free(draw_field *f);
void draw_field_draw(const draw_field *f, int first, int count, int tex, float far_off);       /* they get smaller towards far_off */
void draw_grime(float mud, float wet, float radius, const float col[3]);  /* the next cars; 0, 0: clean and dry */
void draw_grain(int tex);                                /* picture for draw_view.grain: slope in red and green, height in blue */
void draw_corners(void);                                 /* after everything solid, before the sky */
/* the scene up to the next draw_finish becomes the picture DRAW_MIRROR for draw_ui (size in window pixels); 0 = failed */
int  draw_mirror(int w, int h);
#define DRAW_MIRROR (-2)
void draw_mesh_draw(const draw_mesh *m, const float world[12]);  /* 3 axis rows + position row; NULL = identity */
/* for the next meshes: 0 = only their depth, below 1 = mixed with what is behind, 1 = normal */
void draw_fade(float a);
void draw_reflection(int tex);                           /* picture for SHINE_REFLECT */
/* darkens what is behind: triangles with pos, uv and b = strength */
void draw_shadow(const draw_vertex *v, int nv, int tex);
/* see-through triangles, far to near, after the sky: pos, uv, color; a = strength, b = 1 adds light (else it covers,
 * the shape being the picture's alpha); tex -1 = plain; light 1 = rain and snow, hidden under roofs (draw_cast_roof),
 * 2 = smoke, soft where it touches something */
void draw_glow(const draw_vertex *v, int nv, int tex);
void draw_rain(const draw_vertex *v, int nv);           /* as draw_glow without a picture; kept apart by the calm edges (it is new in every picture) */
void draw_sky(const draw_mesh *m, float scale);          /* around the eye, behind everything solid: call it after all meshes */
/* a wet road: draws the ground again as a mirror for what the picture holds so far (after the sky and the lamps, before smoke
 * and rain); time moves the rings of the drops */
void draw_wet(const draw_mesh *ground, float strength, float time);
/* after everything solid, the sky and the wet road, before smoke: shafts of light, headlights and flashes in the air, haze far away */
void draw_air(void);
/* reflections in the lens: pos x, y as for draw_ui; they fade as the place `at` in the world is covered */
void draw_lens(const draw_view *v, const float at[3], const draw_vertex *q, int nv, int tex);
void draw_finish(void);                                  /* scene to the window's size; then draw_ui, then draw_present */
/* flat triangles over the scene: pos x, y from -1, -1 (bottom left) to 1, 1, uv, color, a */
void draw_ui(const draw_vertex *v, int nv, int tex);
void draw_present(int vsync);
void draw_frame_start(void);                            /* before the first drawing of a picture: the card's clock starts */
float draw_gpu_ms(void);                                /* how long the graphics card worked on a recent picture, -1 = not known */
int draw_refresh(void);                                 /* Hz of the screen the window is on, 0 = not known */
int  draw_samples(int n);                                /* multisampling, changeable at any time */
int  draw_read(uint8_t *rgba, int w, int h);             /* last picture at window size */
const char *draw_error(void);
#endif
