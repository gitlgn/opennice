/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - open reimplementation of N.I.C.E. 2
 * The cars of the 1998 demo, taken from the player's own copy of its disc (docs/formats.md, The demo of April 1998). */
#ifndef N2_DEMO_H
#define N2_DEMO_H
#include <stddef.h>
#include <stdint.h>
/* file: zip, disc image or the disc's DATA1.CAB. Writes <to>\Autos\...; NULL if all went well, else what did not,
 * as "english|german" */
const char *demo_import(const char *file, const char *to);
int demo_there(const char *folder);                      /* a finished import */
/* raw deflate into out (room bytes); 1 if the stream is sound */
int demo_inflate(const uint8_t *in, size_t n, uint8_t *out, size_t room, size_t *got);
#endif
