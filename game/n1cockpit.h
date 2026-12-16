/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - open reimplementation of N.I.C.E. 2
 * N.I.C.E. 1's cockpit as a view of its own (own addition, setting "retrocockpit"): the dashboard pictures of the player's
 * N1 folder (PANELS\, Div\monitor.tga, read at run time through n1_dir(), nothing shipped) over the bottom of the
 * picture, with the needles, the green monitor and the Hellcat's bars where nice1.exe puts them (docs/formats.md,
 * "N.I.C.E. 1's cockpit"). */
#pragma once

typedef struct {
    const char *car, *paint;         /* the car's code and the name of its paint picture: N1 cars get the panel of that paint */
    int night;                       /* the night pictures */
    int hellcat;                     /* cars that are not N1's get the Hellcat's panel (else the Mustang's black one) */
    float rpm, kmh;                  /* revolutions a minute, km/h */
    float damage;                    /* 0 .. 1 */
    int weapon;                      /* the item in use (race_items), -1 none */
    int ammo;                        /* what is left of it */
    float left;                      /* 0 .. 1 of a full load */
    int active, flat;                /* the item is switched on; burst tyres */
    float heat;                      /* of the engine, 0 .. 1 (the Hellcat's turbine bar) */
    int mph, german;
    int icons;                       /* N2's item pictures (tuni.TGA) for items N1 has no picture of; -1 none */
    double now;                      /* seconds */
} n1cockpit_state;

int n1cockpit_ready(void);                                       /* N1's panels are there */
void n1cockpit_draw(int w, int h, const n1cockpit_state *s);     /* after draw_finish, window size */
float n1cockpit_top(int w, int h, const n1cockpit_state *s);    /* the top of the panel's solid middle, window pixels from the top; -1 none */
