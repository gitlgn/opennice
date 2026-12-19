/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - the original's cheats (docs/features.md, "Cheats"): words typed anywhere, as n2_arc's window
 * procedure 0x455330 reads them. Kept in memory only, like there. They count only in races on one computer. */
#ifndef N2_CHEAT_H
#define N2_CHEAT_H

enum { CHEAT_IMPACT = 1, CHEAT_MACHTHREE = 2, CHEAT_BUGGYBOY = 4, CHEAT_OVERKILL = 8 };    /* the original's bits of 0x4d4658 */

int  cheat_key(int vk);                  /* every key pressed (virtual key); 1 when it completed a word */
int  cheat_bits(void);
void cheat_say(const char *text);        /* the note at the top right */
void cheat_clear(int bits);
const char *cheat_note(void);            /* what the last word did, for three seconds; else NULL */
int  cheat_race_key(int vk);             /* BUGGYBOY's keys while racing; 1 = it was one */
void cheat_begin(int together);          /* at the start of a race; together: of several computers */
int  cheat_used(void);                   /* this race was changed by a cheat: no records, no ghosts */
int  cheat_is_car(const char *dir);      /* the Funny Car of MACHTHREE: never an opponent, never drawn by lot */
enum { CAREER_CARINFO, CAREER_CLEMENTINE, CAREER_HILDEGARD, CAREER_LISELOTTE, CAREER_ARMANDA, CAREER_LIKEPAMELA, CAREER_MCCOY, CAREER_WORDS };
int  cheat_career_key(int vk, int screen);   /* the career's words, each on its own screen; the word's number, -1 = none */
#endif
