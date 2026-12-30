/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - open reimplementation of N.I.C.E. 2
 * The tracks of N.I.C.E. 1 (1997), turned into N.I.C.E. 2's files while they are read, out of the player's own N1 folder;
 * nothing of them is stored or shipped. Formats: docs/formats.md, "N.I.C.E. 1". */
#pragma once
#include "data.h"
void n1_set_plateau(int on);                             /* land also up on the TRACK PACK's plateaus (own): 1 for the picture, 2 for the engine (cars stand on it) */
void n1_set_dir(const char *dir);                        /* "" = look for the game of GOG.com, then of Steam */
int n1_chosen(void);                                     /* the folder was set (settings file, menu, --set), not found */
int n1_is_folder(const char *dir);                       /* a folder of N.I.C.E. 1 with its tracks */
const char *n1_dir(void);                                /* "" = none found */
int n1_is_track(const char *path);                       /* a path below one of the N1 track folders, or N1\sounds\<file> */
uint8_t *n1_file(const char *path, size_t *size);        /* NULL = not there */
enum { N1_LEVELS = 25 };                                 /* 12 of the game, 13 of the TRACK PACK (German ALL IN ONE only) */
int n1_level(int i, char dir[24], char level[24], char title[64]);       /* i = 0..N1_LEVELS-1, for the menus; 0 = not there */
/* N1's title picture of a level (N1Egypt1, R1Egypt2 ...), by day or night, as a path for n2d_load; 0 = not a track of N1 */
int n1_title(const char *level, int night, char out[64]);
/* A flat object of N1 (Objects\<name>.TBO, its picture on TXPAGES\sprites.tga) as triangles: per corner x, y, z in N2
 * units, u, v of the page (0..1); count of triangles, 0 = none */
int n1_object(const char *name, float *out, int max_tris);
/* i-th picture of the N1 tracks for the HD add-on: its path as the renderer asks for it, the N1 file it comes from
 * (pictures of the same file are the same), and whether it is mostly lettering (signs, adverts); 0 = no more */
int n1_picture(int i, char path[80], char src[80], int *text);
enum { N1_JUMP = 1, N1_LOOP = 2, N1_BANK = 3 };
/* Per road point of a level of N1 (as the engine numbers them): N1_JUMP over a jump's gap (land: where a fallen car goes),
 * N1_LOOP in a loop, N1_BANK where the road leans so far to the side that a car at rest slides off, else 0. 0 = not a track of N1. */
int n1_zones(const char *track, const char *level, int n, signed char *zone, int *land);
