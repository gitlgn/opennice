/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - the tables in the player's nice_2.dat (docs/formats.md, "nice_2.dat"): prices, prizes, sponsors, clips. */
#ifndef N2_TABLES_H
#define N2_TABLES_H

int  tables_load(const char *game_dir);                  /* 0 = no such file or not readable */
int  table_rows(const char *table);
void table_text(const char *table, int row, const char *column, char *out, int size);      /* "" = not there */
double table_number(const char *table, int row, const char *column);   /* also with a decimal comma */
int  table_find(const char *table, const char *column, const char *value);                 /* row or -1 */

#endif
