/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - building a race's engine memory from the game files (world.c) and running
 * the race (session.c). Only for the native program (N2_NATIVE, see n2mem.h). */
#ifndef N2_WORLD_H
#define N2_WORLD_H
#include <stddef.h>
#include "physics.h"

#define N2_HEAP       0x20000000u   /* where the tables go */
#define N2_MESHES     0x4af548u     /* 28 bytes per mesh type */
#define N2_NEXT_TYPE  0x4b2d54u
#define N2_CAR_TYPES  0x4cbe08u     /* 512 bytes per car type */
#define N2_SPARKS     0x499310u     /* 256 of 0x34 bytes */
#define N2_DRIVERS    0x4c5b2cu     /* 372 bytes per driver */
#define ROAD_BASE     0x4b2fb0u
#define ROAD_COUNT    0x4b2e70u
#define ROAD_SIZE     104u

/* supplied by the program */
int n2_heap_commit(uint32_t a, uint32_t n);                 /* zeroed memory at a */
uint8_t *n2_load_file(const char *path, size_t *size);      /* a file of the game, zero byte behind; free() it */
int n2_load_sample(const char *path, int always);           /* the next handle; -1 if the file is missing (always: never) */

void n2_heap_reset(void);
uint32_t n2_heap_alloc(uint32_t n);
uint32_t n2_heap_top(void);
void n2_text(uint32_t a, char *out, unsigned room);
int n2_texture_handle(const char *name);
char *n2_text_line(char **t);                               /* the text reader 0x42eb20: next line or NULL */
int n2_build_track(const char *track, const char *level);
int n2_load_car_types(const char *const *folder, int n);
void n2_startup_drivers(void);
int n2_add_car(int driver);                                 /* car index or -1 */
void n2_car_constants(int car);

/* sound_load.c */
void n2_load_sounds(const char *track, const char *level);  /* after the cars were added */

/* session.c */
void n2_world_reset(void);
int n2_race_setup(int drivers, char level[13]);             /* from the options block 0x4d3e14 */
void n2_session_start(int autopilot);
void n2_item_slots(void);                                   /* 0x444b80: which items each car has; for the cheat OVERKILL */
void n2_race_frame(double dt);                              /* drivers, physics, race logic, effects */
#endif
