/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - opennice2.log beside the program: what ran, how fast, marked places and where it broke.
 * Stays on the player's computer; no names and no folders are written. */
#ifndef LOG_H
#define LOG_H
void log_open(const char *file);         /* keeps the last one as .old; without it nothing is written */
void log_line(const char *format, ...);
void log_crash(const char *what, void *exception_pointers);      /* the places as offsets into the program, see build\opennice2.map */
#endif
