/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - open reimplementation of N.I.C.E. 2
 * Finer car bodies and round wheels (own addition). */
#ifndef N2_REFINE_H
#define N2_REFINE_H
#include "data.h"
/* new meshes, NULL if it does not work; k: into how many parts every edge is cut */
n2d_mesh *refine_wheel(const n2d_mesh *m, int k);        /* NULL also for wheels that are no even polygons */
n2d_mesh *refine_body(const n2d_mesh *m, int k, const float *light, float **lights);     /* k = 1: only better normals. lights: those of the
                                                          * new corners, free() them; both may be NULL */
#endif
