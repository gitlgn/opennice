/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - see films.h. What Eddi says comes from the player's nice_2.dat (table GERMAN); which clip has which text was
 * found by the tables that name both and checked by the length of the clips. */
#define _CRT_SECURE_NO_WARNINGS
#include <ctype.h>
#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "career.h"
#include "films.h"
#include "menu.h"
#include "n1track.h"
#include "tables.h"

#define T(en, de) (g_set.german ? (de) : (en))
int g_films_quiet;
char g_film_tip[160];

/* ---- remarks ---- */
void eddi_say(const char *clip)
{
    char s[200], path[64], *p, *pick = NULL;
    int n = 0;
    if (g_set.eddi < 2 || g_films_quiet)
        return;
    snprintf(s, sizeof s, "%s", clip);
    for (p = strtok(s, "|"); p; p = strtok(NULL, "|"))
        if (rand() % ++n == 0)
            pick = p;
    if (pick) {
        snprintf(path, sizeof path, "%s%s.avi", strchr(pick, '\\') ? "" : "EddiAVIs\\", pick);
        career_clip(path);
    }
}

void eddi_once(int what, const char *clip)
{
    static unsigned said;
    if (!(said & 1u << what))
        said |= 1u << what, eddi_say(clip);
}

void eddi_group(const char *group)
{
    if (g_set.eddi > 1 && !g_films_quiet)
        career_clip(group);
}

void eddi_place(int place, int out)
{
    if (g_set.eddi > 1 && !g_films_quiet)
        career_place_clip(place, out);
}

void eddi_hello(int days)
{
    if (days > 6)
        eddi_say("auffor01|auffor02|allgem08");
    else
        eddi_group("Spielstart");
}

void eddi_track(const char *level)
{
    static char said[12][40];
    static int n;
    char name[24], clip[40];
    int i;
    for (i = 0; level[i] && i < 23; i++)
        name[i] = (char)toupper((unsigned char)level[i]);
    name[i] = 0;
    table_text("StreckenDB", table_find("StreckenDB", "RealNameEngine", name), "EddiAVI", clip, sizeof clip);
    for (i = 0; i < n && strcmp(said[i], clip); i++)
        ;
    if (!clip[0] || i < n || n == 12 || g_set.eddi < 2 || g_films_quiet)
        return;
    strcpy(said[n++], clip), career_clip(clip);
}

void eddi_idle(double s)                                 /* twice, then he lets it be until somebody comes back */
{
    static int told;
    if (s < 60)
        told = 0;
    else if (told < 2 && s > 60 + 120 * told)
        told++, rand() % 3 ? eddi_group("SpStartPause") : eddi_say("allgem01|allgem02|willis12|willis01");
}

void eddi_tip(void)
{
    static const char *const en[] = {
        "Braking puts weight on the front wheels: brake before the curve, not in it.", "F2 shows the map, F3 the mirror, F4 the names. F8 takes everything away.",
        "The red curve arrow means: too fast for what comes next.", "Nitro heats the engine. Let go before the bar is red, or the engine takes damage.",
        "Tyres are the cheapest way to more grip. The engine is the dearest way to more speed.", "Repair early: what is broken costs speed in the next race.",
        "In training your ghost drives with you, as soon as you have a lap.", "The opponents' strength is in the race options. There is no shame in 60 %.",
        "Every track can be driven reversed and mirrored: four tracks for one.", "A car is sold for 60 % of what it cost. Think before you buy.",
        "Places 1 to 3 of a season take you up a league and give you its key.", "In a knock-out the last one of every race is out. Better fifth than eighth.",
        "Weapons work from the eighth second on. Until then: stay away from the others.", "R puts the car back onto the road. That costs less time than a ditch.",
        "With F6 you mark a moment for the log, should anything look wrong.", "Keep to the racing line in the rain, and brake twice as early."};
    static const char *const de[] = {
        "Bremsen dr\xfc" "ckt die Vorderr\xe4" "der an den Boden: vor der Kurve bremsen, nicht darin.", "F2 zeigt die Karte, F3 den Spiegel, F4 die Namen. F8 nimmt alles weg.",
        "Der rote Kurvenpfeil hei\xdft: zu schnell f\xfcr das, was kommt.", "Nitro heizt den Motor auf. Lass los, bevor der Balken rot ist, sonst nimmt er Schaden.",
        "Reifen sind der billigste Weg zu mehr Haftung. Der Motor ist der teuerste zu mehr Tempo.", "Repariere fr\xfch: Was kaputt ist, kostet im n\xe4" "chsten Rennen Tempo.",
        "Im Training f\xe4hrt dein Geist mit, sobald du eine Runde hast.", "Die St\xe4rke der Gegner steht in den Rennoptionen. 60 % sind keine Schande.",
        "Jede Strecke geht auch r\xfc" "ckw\xe4rts und gespiegelt: vier Strecken zum Preis von einer.", "Ein Auto bringt beim Verkauf 60 % vom Preis. Also erst denken, dann kaufen.",
        "Platz 1 bis 3 einer Saison bringt dich eine Liga hoch und gibt dir ihren Schl\xfcssel.", "Beim Knock-out fliegt immer der Letzte raus. Lieber F\xfcnfter als Achter.",
        "Waffen gehen ab der achten Sekunde. Bis dahin: Abstand halten.", "R setzt das Auto zur\xfc" "ck auf die Stra\xdf" "e. Das kostet weniger Zeit als ein Graben.",
        "Mit F6 merkst du dir eine Stelle im Log, falls etwas komisch aussieht.", "Bleib bei Regen auf der Ideallinie und bremse doppelt so fr\xfch."};
    static int at = -1;
    char path[64];
    const int n = sizeof en / sizeof *en;
    at = at < 0 ? rand() % n : (at + 1) % n;
    snprintf(g_film_tip, sizeof g_film_tip, "%s", T(en, de)[at]);
    career_show("EddiAVIs\\rein_01.avi");                /* he comes, introduces it, talks, goes: made for this, but never used by the original */
    snprintf(path, sizeof path, "EddiAVIs\\tipdtg%02d.avi", 1 + rand() % 9), career_show(path);
    career_show("EddiAVIs\\reden_01.avi"), career_show("EddiAVIs\\raus_01.avi");
}

/* ---- the list ---- */
enum { MOST = 400 };
static const char *const folder[4] = {"EddiAVIs", "DivAVIs", "Tune_upS\\TuneAVIs", "Sponsor\\SponAVIs"};
static const struct { const char *start; int group, text; const char *en, *de; } kind[] = {     /* text: number of what the first one says, 0 = unsure */
    {"spstar", 0, 386, "", ""}, {"anfang", 0, 391, "", ""}, {"auffor", 0, 738, "", ""}, {"beend_", 0, 689, "", ""}, {"tipdtg", 0, 746, "", ""},
    {"drink", 0, 0, "Break: a drink", "Pause: trinken"}, {"niesen", 0, 0, "Break: sneezing", "Pause: niesen"}, {"rasieren", 0, 0, "Break: shaving", "Pause: rasieren"},
    {"ducken", 0, 0, "Break: ducking", "Pause: ducken"}, {"lesen", 0, 0, "Break: reading", "Pause: lesen"}, {"rein_", 0, 0, "Eddi comes", "Eddi kommt"},
    {"raus_", 0, 0, "Eddi goes", "Eddi geht"}, {"reden_", 0, 0, "Eddi talks", "Eddi redet"}, {"pause_", 0, 0, "Eddi waits", "Eddi wartet"},
    {"allgem", 1, 738, "", ""}, {"fehler", 1, 701, "", ""}, {"geld", 1, 716, "", ""}, {"spiler", 1, 722, "", ""}, {"willis", 1, 761, "", ""},
    {"pl1_", 2, 0, "Place 1", "Platz 1"}, {"pl2_", 2, 0, "Place 2", "Platz 2"}, {"pl3_", 2, 0, "Place 3", "Platz 3"}, {"pl45_", 2, 0, "Places 4 and 5", "Platz 4 und 5"},
    {"pl67_", 2, 0, "Places 6 and 7", "Platz 6 und 7"}, {"pl8_", 2, 0, "Place 8", "Platz 8"}, {"wk_", 2, 680, "", ""},
    {"sieger", 2, 0, "On the podium, place", "Auf dem Treppchen, Platz"}, {"looser", 2, 0, "The loser", "Der Verlierer"}, {"autoweg", 2, 0, "The car is gone", "Das Auto ist weg"},
    {"gameover", 2, 0, "Game over", "Game over"},
    {"m1_", 3, 668, "", ""}, {"m23_", 3, 671, "", ""}, {"m456_", 3, 674, "", ""}, {"m78_", 3, 677, "", ""}, {"go_", 3, 686, "", ""}, {"spg_", 3, 695, "", ""},
    {"edinbox", 3, 0, "Not promoted", "Kein Aufstieg"}, {"key_b", 3, 0, "Key: Rookie", "Schl\xfcssel: Rookie"}, {"key_s", 3, 0, "Key: Amateur", "Schl\xfcssel: Amateur"},
    {"key_g", 3, 0, "Key: Pro", "Schl\xfcssel: Profi"}, {"key_r", 3, 0, "Key: Master", "Schl\xfcssel: Meister"}, {"meistakl", 3, 0, "Champion of all classes", "Meister aller Klassen"},
    {"ed_end", 3, 0, "Thank you, Eddi", "Danke, Eddi"}, {"szenen", 4, 728, "", ""}, {"fahrer", 4, 0, "About a driver", "\xdc" "ber einen Fahrer"},
    {"n2_intro", 5, 0, "Intro N.I.C.E. 2", "Vorspann N.I.C.E. 2"}, {"SpIntro", 5, 0, "Opening", "Spielvorspann"}, {"intarcad", 5, 0, "Arcade opening", "Arcade-Vorspann"},
    {"edhimsel", 5, 0, "Eddi introduces himself", "Eddi stellt sich vor"}, {"synetic", 5, 0, "Synetic", "Synetic"}, {"firmen", 5, 0, "The companies", "Die Firmen"},
    {"MBYTE", 5, 0, "The publisher", "Der Verlag"},
    {"v8", 6, 0, "Engine V8", "Motor V8"}, {"v12", 6, 0, "Engine V12", "Motor V12"}, {"reifen", 6, 0, "Tyres", "Reifen"}, {"bremse", 6, 0, "Brakes", "Bremsen"},
    {"fahrwerk", 6, 0, "Suspension", "Fahrwerk"}, {"armor", 6, 0, "Body armour", "Panzerung"}, {"nitro", 6, 0, "Nitro booster", "Nitrobooster"}, {"kommplt", 6, 0, "Complete set", "Komplettset"}};

const char *film_group(int g)
{
    static const char *const en[] = {"Eddi: menus and tips", "Eddi: remarks", "After the race", "Championship", "Tracks and drivers", "Openings and companies", "Tuning and weapons", "Sponsors", "N.I.C.E. 1: films", "N.I.C.E. 1: the Hellcat pilot", "N.I.C.E. 1: shop"};
    static const char *const de[] = {"Eddi: Men\xfcs und Tipps", "Eddi: Spr\xfc" "che", "Nach dem Rennen", "Meisterschaft", "Strecken und Fahrer", "Vorsp\xe4nne und Firmen", "Tuning und Waffen", "Sponsoren", "N.I.C.E. 1: Filme", "N.I.C.E. 1: der Hellcat-Pilot", "N.I.C.E. 1: Laden"};
    return T(en, de)[g];
}

static void said(int n, char *out, int size)             /* text n on one line */
{
    char id[8], *r, *w = out;
    snprintf(id, sizeof id, "%d", n);
    table_text("GERMAN", table_find("GERMAN", "Index", id), "AusgabeText", out, size);
    for (r = out; *r; r++)
        if ((unsigned char)*r > ' ')
            *w++ = *r;
        else if (w > out && w[-1] != ' ')
            *w++ = ' ';
    while (w > out && w[-1] == ' ')
        w--;
    *w = 0;
}

static void linked(const char *table, const char *key, const char *name, const char *column, char *out, int size)     /* a name that may be "|number|" */
{
    table_text(table, table_find(table, key, name), column, out, size);
    if (out[0] == '|')
        said(atoi(out + 1), out, size);
}

static int order(const void *a, const void *b)
{
    const film_info *x = a, *y = b;
    return x->group != y->group ? x->group - y->group : _stricmp(x->path, y->path);
}

static void describe(film_info *f, int where, const char *file)
{
    char name[32];
    int i, n, digits;
    snprintf(name, sizeof name, "%.*s", (int)strcspn(file, "."), file);
    for (digits = (int)strlen(name); digits && isdigit((unsigned char)name[digits - 1]); digits--)
        ;
    n = atoi(name + digits);
    f->group = where == 0 ? 1 : where == 1 ? 5 : where == 2 ? 6 : 7;
    if (where == 3) {
        linked("Sponsoren", "SponsorAVI", name, "SponsorName", f->title, sizeof f->title);
        linked("Sponsoren", "SponsorAVI", name, "Slogan", f->text, sizeof f->text);
    }
    for (i = 0; i < (int)(sizeof kind / sizeof *kind) && where != 3; i++)
        if (!_strnicmp(name, kind[i].start, strlen(kind[i].start)) && (where == 2) == (kind[i].group == 6)) {
            const char *t = T(kind[i].en, kind[i].de);
            f->group = kind[i].group;
            if (kind[i].text && n)
                said(kind[i].text + n - 1, f->text, sizeof f->text);
            snprintf(f->title, sizeof f->title, n && strcmp(name, "v8") && strcmp(name, "v12") && strncmp(name, "rein", 4) && strncmp(name, "raus", 4) && strncmp(name, "reden", 5) && strncmp(name, "pause", 5) && strncmp(name, "n2", 2)
                     ? (!strncmp(name, "sieger", 6) ? "%s %d" : "%s (%d)") : "%s", t, n);
            break;
        }
    if (where == 2 && !f->title[0]) {                    /* weapons: what they are called in the game */
        for (i = 0; name[i]; i++)
            name[i] = (char)toupper((unsigned char)name[i]);
        linked("Tuningteile", "AVIIndex", name, "NamedesTuningteils", f->title, sizeof f->title);
        linked("Tuningteile", "AVIIndex", name, "Funktionsbeschreibung", f->text, sizeof f->text);
    }
    if (f->text[0] && where < 2) {                       /* the beginning of what he says */
        snprintf(f->title, sizeof f->title, "%.52s", f->text);
        if (strlen(f->text) > 52)
            *(strrchr(f->title, ' ') ? strrchr(f->title, ' ') : f->title + 48) = 0, strcat(f->title, " ...");
    }
    if (!f->title[0])
        snprintf(f->title, sizeof f->title, "%s", name);
}

/* the clips of N.I.C.E. 1, when the player has it; its credits (synetic.avi) are left out: names of people */
static const struct { const char *file, *en, *de; } n1_clip[] = {
    {"INTRO.AVI", "Intro N.I.C.E. 1", "Vorspann N.I.C.E. 1"}, {"TPINTRO.AVI", "Intro Track Pack", "Vorspann Track Pack"}, {"EXTRO.AVI", "End of the game", "Abspann-Film"},
    {"IMPALA.AVI", "Impala", "Impala"}, {"HELLCAT.AVI", "Hellcat", "Hellcat"}, {"DANCE.AVI", "The pilot dances", "Der Pilot tanzt"},
    {"DRUNKEN.AVI", "The pilot staggers", "Der Pilot torkelt"}, {"MBYTE.AVI", "The publisher", "Der Verlag"},
    {"MOTOR.FLI", "Engine", "Motor"}, {"BREMSE.FLI", "Brakes", "Bremsen"}, {"FAHRWERK.FLI", "Suspension", "Fahrwerk"}, {"REIFEN.FLI", "Tyres", "Reifen"},
    {"VERST.FLI", "Roll cage", "\xdc" "berrollk\xe4" "fig"}, {"KOMPLSET.FLI", "Complete set", "Komplettset"}, {"NITRO.FLI", "Nitro", "Nitro"},
    {"LEITPLF.FLI", "Crash barrier deflector", "Leitplankenabweiser"}, {"SUCCER.FLI", "Suction device", "Saugvorrichtung"}, {"KUGELW.FLI", "Ball bearings", "Kugellager"},
    {"NAGELW.FLI", "Nails", "N\xe4gel"}, {"OELWERF.FLI", "Oil", "\xd6l"}, {"MINE.FLI", "Mine", "Mine"}, {"MGUN.FLI", "Machine gun", "Maschinengewehr"},
    {"EMP.FLI", "EMP", "EMP"}, {"RAKWERF.FLI", "Rockets", "Raketen"}, {"REPAIR.FLI", "Overhaul", "\xdc" "berholung"}, {"FIRSTAID.FLI", "First aid", "Erste Hilfe"},
    {"WHEEL.FLI", "Wheel", "Rad"}, {"AUSVERK.FLI", "Sold out", "Ausverkauft"}, {"BLEIFUSS.FLI", "Lead foot", "Bleifu\xdf"}, {"FUCHSS.FLI", "Fox tail", "Fuchsschwanz"},
    {"PEZ.FLI", "Sweet dispenser", "Bonbonspender"}, {"SCHAEDEL.FLI", "Skull gear knob", "Totenkopf-Schaltknauf"}, {"SKOPF.FLI", "Shrunken head", "Schrumpfkopf"},
    {"TOILETTE.FLI", "Toilet roll cover", "Klorollenh\xfctchen"}, {"WUERFEL.FLI", "Dice for the mirror", "W\xfcrfel f\xfcr den Spiegel"}, {"ZIGARRE.FLI", "Cigar", "Zigarre"}};

static int n1_clips(film_info *list, int n, int max)
{
    static const char *const dir[3] = {"VIDEOS", "VIDEOS\\HELLPILOT", "A"};
    int k, i;
    for (k = 0; k < 3 && n1_dir()[0]; k++) {
        char pat[400];
        struct _finddata_t f;
        intptr_t h;
        snprintf(pat, sizeof pat, "%s\\%s\\*.%s", n1_dir(), dir[k], k == 2 ? "fli" : "avi");
        if ((h = _findfirst(pat, &f)) == -1)
            continue;
        do {
            film_info *c = &list[n];
            if (n >= max || strlen(f.name) >= 32 || !_stricmp(f.name, "synetic.avi"))
                continue;
            c->group = 8 + k, c->text[0] = 0;
            snprintf(c->path, sizeof c->path, "N1\\%s\\%s", dir[k], f.name);
            snprintf(c->title, sizeof c->title, "%.*s", (int)strcspn(f.name, "."), f.name);
            if (k == 1)
                snprintf(c->title, sizeof c->title, "%s (%d)", T("Remark", "Spruch"), atoi(f.name + strcspn(f.name, "0123456789")));
            for (i = 0; i < (int)(sizeof n1_clip / sizeof *n1_clip); i++)
                if (!_stricmp(f.name, n1_clip[i].file))
                    snprintf(c->title, sizeof c->title, "%s", T(n1_clip[i].en, n1_clip[i].de));
            n++;
        } while (_findnext(h, &f) == 0);
        _findclose(h);
    }
    return n;
}

int film_list(const film_info **out)
{
    static film_info *list;
    static int n, lang = -1;
    static char n1[260];
    int k;
    *out = list;
    if (lang == g_set.german && !strcmp(n1, n1_dir()))
        return n;
    lang = g_set.german, n = 0, snprintf(n1, sizeof n1, "%s", n1_dir());
    if (!list && (list = calloc(MOST, sizeof *list)) == NULL)
        return 0;
    memset(list, 0, MOST * sizeof *list);
    for (k = 0; k < 4; k++) {
        char pat[400];
        struct _finddata_t f;
        intptr_t h;
        snprintf(pat, sizeof pat, "%s\\%s\\*.avi", g_game_dir, folder[k]);
        if ((h = _findfirst(pat, &f)) == -1)
            continue;
        do {
            if (n < MOST && strlen(f.name) < 32)
                snprintf(list[n].path, sizeof list[n].path, "%s\\%s", folder[k], f.name), describe(&list[n], k, f.name), n++;
        } while (_findnext(h, &f) == 0);
        _findclose(h);
    }
    n = n1_clips(list, n, MOST);
    qsort(list, (size_t)n, sizeof *list, order);
    *out = list;
    return n;
}
