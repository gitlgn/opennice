/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - open reimplementation of N.I.C.E. 2
 * The HD add-on: makes the game's pictures larger on the player's own computer (docs/renderer.md, HD textures).
 * The add-on is a folder "hdtool" beside the program (Real-ESRGAN ncnn Vulkan and the model 4x-HDCube, both unchanged);
 * the pictures go to the folder "hd" beside the program. Nothing of the game is ever shipped made larger. */
#ifndef N2_HDMAKE_H
#define N2_HDMAKE_H
typedef struct {
    int running, done, total, failed, finished;           /* finished: the last run went through to the end */
    char why[120];                                        /* why it stopped, "english|german", or "" */
} hd_state;
int hd_tool_there(void);                                  /* the add-on lies beside the program */
void hd_toggle(void);                                     /* start (again; what is there stays) or stop */
void hd_progress(hd_state *s);
void hd_stop(void);                                       /* at the end of the program: waits for the picture in work */
#endif
