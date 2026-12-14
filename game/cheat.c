/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - the original's cheats. n2_arc and n2_std collect every key pressed (WM_KEYDOWN, the virtual key) in a
 * buffer and compare it with five words (table 0x46f688); a key that fits none of them empties the buffer. Here the
 * same, but a word typed again switches its cheat off (there only ALLOFF does). What they do in a race: race.c. */
#define _CRT_SECURE_NO_WARNINGS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "cheat.h"
#include "menu.h"
#include "race.h"
#include "log.h"

static const char *const g_word[5] = {"IMPACT", "MACHTHREE", "OVERKILL", "ALLOFF", "BUGGYBOY"};    /* in the original's order */
static const int g_bit[5] = {CHEAT_IMPACT, CHEAT_MACHTHREE, CHEAT_OVERKILL, 0, CHEAT_BUGGYBOY};
static char g_typed[32];
static int g_ntyped, g_bits, g_used, g_together;
static char g_note[96];
static ULONGLONG g_note_until;

static void say(const char *english, const char *german)
{
    snprintf(g_note, sizeof g_note, "Cheat: %s", g_set.german ? german : english);
    g_note_until = GetTickCount64() + 3000;
}

static void said(int w, int on)
{
    static const char *const en[5][2] = {
        {"endless ammunition off", "endless ammunition for every car"},
        {"Funny Car off", "the Funny Car from the next race on"},
        {"no weapons for you", "your weapons in the next race"},
        {"", "all off"},
        {"developer keys off", "developer keys: W repair, A autopilot, 9 / 6 opponents stronger / weaker"}};
    static const char *const de[5][2] = {
        {"endlose Munition aus", "endlose Munition f\xfcr alle Autos"},
        {"Funny Car aus", "Funny Car ab dem n\xe4" "chsten Rennen"},
        {"keine Waffen f\xfcr dich", "deine Waffen im n\xe4" "chsten Rennen"},
        {"", "alles aus"},
        {"Entwicklertasten aus", "Entwicklertasten: W reparieren, A Autopilot, 9 / 6 Gegner st\xe4rker / schw\xe4" "cher"}};
    say(en[w][on], de[w][on]);
}

int cheat_key(int vk)
{
    int w, fits = 0;
    if (vk <= 0 || vk > 255)
        return 0;
    if (g_ntyped >= (int)sizeof g_typed - 1)
        g_ntyped = 0;
    g_typed[g_ntyped++] = (char)vk, g_typed[g_ntyped] = 0;
    for (w = 0; w < 5; w++) {
        const char *s = g_word[w];
        int k = 0;
        while (s[k] && g_typed[k] && s[k] == g_typed[k])
            k++;
        if (!s[k]) {                                     /* the whole word */
            int on = g_bit[w] && !(g_bits & g_bit[w]);
            g_ntyped = 0;
            if (!g_bit[w])
                g_bits = 0;
            else
                g_bits ^= g_bit[w];
            if (on && g_bit[w] == CHEAT_IMPACT && !g_together)
                g_used = 1;                              /* it works at once, also in the race that runs */
            said(w, g_bit[w] ? on : 1);
            log_line("cheat %s: %s", s, g_bit[w] && !on ? "off" : "on");
            return 1;
        }
        fits |= !g_typed[k];                             /* what was typed is the beginning of this word */
    }
    if (!fits)
        g_ntyped = 0;
    return 0;
}

int cheat_bits(void) { return g_bits; }
void cheat_clear(int bits) { g_bits &= ~bits; }

const char *cheat_note(void) { return g_note[0] && GetTickCount64() < g_note_until ? g_note : NULL; }

void cheat_begin(int together)
{
    g_together = together;
    g_used = !together && (g_bits & (CHEAT_IMPACT | CHEAT_MACHTHREE | CHEAT_OVERKILL));
}

int cheat_used(void) { return g_used; }
int cheat_is_car(const char *dir) { return dir && !_stricmp(dir, "cheat"); }

int cheat_race_key(int vk)
{
    int r;
    if (!(g_bits & CHEAT_BUGGYBOY) || g_together)
        return 0;
    switch (vk) {
    case 'W':
        if ((r = race_cheat(RACE_CHEAT_REPAIR)) >= 0)
            say("repaired", "repariert");
        break;
    case 'A':
        if ((r = race_cheat(RACE_CHEAT_PILOT)) >= 0)
            say(r ? "the computer drives" : "you drive", r ? "der Computer f\xe4hrt" : "du f\xe4hrst");
        break;
    case '9': case '6':
        if ((r = race_cheat(vk == '9' ? RACE_CHEAT_HARDER : RACE_CHEAT_EASIER)) >= 0) {
            char s[40];
            snprintf(s, sizeof s, g_set.german ? "Gegner %d %%" : "opponents %d %%", r);
            say(s, s);
        }
        break;
    default:
        return 0;
    }
    g_used |= r >= 0;
    log_line("cheat key %c: %d", vk, r);
    return 1;
}
