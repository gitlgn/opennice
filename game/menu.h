/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - open reimplementation of N.I.C.E. 2
 * Front end: one set of menus for the parts of n2_arc and n2_std (docs/menus.md section 8), drawn over a live
 * scene with the original bars, fonts and colours. Keyboard, mouse and gamepad. */
#ifndef N2_MENU_H
#define N2_MENU_H
#include "data.h"

typedef struct {
    int track, car, paint, weather, laps, opponents, strength, damage, items;      /* race */
    int full, scale, aa, vsync, fps, sounds, german, manual;     /* scale in quarters, aa as power of two */
    int effects, others, track_sounds, speaker, music;            /* volumes in percent; announcements on or off */
    int map, mirror, names, arrows, wear, display;                     /* in the race; display: all of it */
    int shadows, corners, glow;                          /* modern light; shadows: off, normal, fine */
    int rumble;                                          /* strength of the gamepad's motors in percent */
    int wet, flares;                                     /* shiny road in the rain, reflections in the lens */
    int random, reverse /* + 2: mirrored */, field, adapt, wait, nitro, trees, realistic, gravity, grip, bykm, km;     /* race options; field: 0 class, 1 all cars, 2 the same car */
    int brakeback, mph;                                  /* the brake also puts in the reverse gear; speed in miles */
    int goal, triallaps, ghost, clearghost;              /* training: goal 0 the lap, 1 a whole race; ghost: 0 none, 1 of this car, 2 the best */
    int spring, gears, tyres;                            /* set-up of the player's car, see race_options */
    int hunt;                                            /* quick race: as g_hunt, 3 death match */
    int demo, old;                                       /* show the imported demo's cars; its look for cars renamed later */
    int air;                                             /* haze, light in the air, light of explosions, lit smoke */
    int nature;                                          /* fine ground, wind and grass: 0 as in 1998, 1, 2 denser and further */
    int eddi;                                            /* his clips: 0 none, 1 career, 2 everywhere */
    int hdr, gloss;                                      /* light beyond white; paint and windows: 0 as in 1998, 1 mirror, 2 finer */
    int music_off[2], ownmusic;                          /* titles of N.I.C.E. 2 and 1 switched off, one bit each; the player's own folder on */
    int blur, calm;                                      /* motion blur: 0 off, 1 light, 2 strong; calm edges far away */
    int eye;                                             /* the eye gets used to the dark (tunnels) */
    int grime;                                           /* mud off the road and rain on the cars */
    int spray;                                           /* water thrown up behind the wheels in the rain */
    int heat;                                            /* hot air shimmers over the road and behind the cars */
    int film;                                            /* film look of the TV cameras and the car in the menus */
    int relief;                                          /* rock, walls and road get a relief out of their pictures */
    int hdtex;                                           /* pictures of the HD add-on (folder hd beside the program) */
    int career_adapt;                                    /* own: the career's opponents follow the player (0 = as the original) */
    int arms[8];                                         /* own: the eight weapons when items is 2 (item + 1, 0 none) */
    int paid_repair;                                     /* own: the repair after a race is paid, and only when the money is enough (0 = as the original, career.c after_race) */
    int vol;                                             /* own: light of the sun in the air as beams through openings (0 = as before) */
    int n1plain;                                         /* own: N.I.C.E. 1's tracks without the help over jumps and through loops (0 = with it) */
    int n1land;                                          /* own: land up on the plateaus of N.I.C.E. 1's TRACK PACK (0 = as N1) */
    int controller;                                      /* own: which controller drives: 0 the one used last, 1 to 4 that one (pads.c) */
    int controller_id;                                   /* own: the device chosen there, maker << 16 | product (0 = unknown) */
    int n1arms_off;                                      /* own: weapons "all" without N.I.C.E. 1's ball bearings and deflector (0 = with them) */
    int n1titles;                                        /* own: N.I.C.E. 1's title picture before a race on its tracks or in its cars */
    int warmup;                                          /* laps alone directly before a race (the original's option bit 0x1000000) */
    int dents;                                           /* the original's dents on the cars */
    int fine;                                            /* own: cars with rounder bodies and wheels (refine.c) */
    int streetlamps;                                     /* own: they shine in the evening and at night (0 = dark as in 1998) */
    /* new ones only here at the end: g_set in menu.c is filled by position */
} menu_settings;
extern menu_settings g_set;
void menu_pads(void);                                    /* they have changed: show it */
extern int g_pads, g_pad_now;                            /* controllers that are there (a bit each), the one that drives (-1 = none); main.c */

typedef struct { char dir[24], level[24], title[64]; } menu_level;
typedef struct { char dir[32], title[48]; int paints, klass; char old_title[48]; int old_paints, demo; } menu_car;    /* old: in the demo; demo: only there */
extern menu_level *g_levels;
extern menu_car *g_cars;
extern int g_nlevels, g_ncars, g_nhidden;                /* hidden: the last ones are not in the original's list; never drawn by lot */

enum { MENU_NOTHING, MENU_TRACK /* other track chosen */, MENU_CAR /* car or paint */, MENU_LOOK /* conditions */,
       MENU_PICTURE /* graphics settings */, MENU_SOUND /* volumes */, MENU_RUMBLE, MENU_RIDE, MENU_REPLAY, MENU_RESUME, MENU_LEAVE, MENU_QUIT, MENU_START, MENU_WATCH /* the race just driven */,
       MENU_CARS /* demo cars on or off */, MENU_IMPORT, MENU_HDMAKE,
       MENU_SAVE /* the race just driven as a file */,
       MENU_RACE, MENU_TRIAL /* new ones; MENU_START repeats the last */, MENU_TUNE /* set-up changed */, MENU_FINISH /* ends the training */,
       MENU_ARCNEW /* a new arcade game */, MENU_ARCRACE, MENU_GIVEUP /* ends an arcade race as the last */, MENU_PLACES /* after its result */, MENU_ARCADE,
       MENU_CARNEW /* a new career */, MENU_CARRACE, MENU_CAREER, MENU_SPECIAL, MENU_TEST /* drive of the dealer's car */, MENU_DEALER /* back from it */, MENU_SEASONEND /* before its last race */, MENU_SERIES,
       MENU_LAN /* looks for games */, MENU_LANOPEN, MENU_LANJOIN /* menu_lan_game */, MENU_READY, MENU_LANRACE, MENU_LANLEAVE, MENU_REMOVE, MENU_MUSICDIR /* choose the own folder */,
       MENU_N1DIR /* choose the folder of N.I.C.E. 1 */, MENU_N1GOG /* back to the installation found by itself */, MENU_OPEN /* menu_open_what in the browser or the Explorer */ };
int  menu_series(void);                                  /* sets the own car, keeps the track; 1 = with weapons */
void menu_dealer(void);
extern int g_death;                                      /* death match */
extern int g_event, g_hunt /* fox hunting: 1 the player is the fox, 2 a hunter */;                                      /* what is driven: 0 a race, 1 training for the best lap, 2 alone over a distance, 3 a race of the arcade game, 4 of the career, 5 a special race of it */
extern int g_arc_race;                                   /* which one */
enum { KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT, KEY_OK, KEY_BACK };
enum { SCREEN_MAIN, SCREEN_RACE, SCREEN_REPLAYS, SCREEN_SETTINGS, SCREEN_QUIT, SCREEN_PAUSE, SCREEN_HALT /* pause in a race */, SCREEN_RESULT, SCREEN_FAILED, SCREEN_KEYS, SCREEN_SOUND, SCREEN_DISPLAY, SCREEN_OPTIONS, SCREEN_RECORDS, SCREEN_TRIAL, SCREEN_TUNE,
       SCREEN_SIGN /* a new arcade game */, SCREEN_ARCADE, SCREEN_PLACES, SCREEN_FAME,
       SCREEN_CARNEW, SCREEN_CAREER, SCREEN_SHOP, SCREEN_DEALER, SCREEN_SPONSOR, SCREEN_SEASON, SCREEN_LADDER, SCREEN_HUNT, SCREEN_ARMS, SCREEN_SERIES, SCREEN_LAN /* games in this house */, SCREEN_LOBBY, SCREEN_FILMS, SCREEN_KEYBOARD, SCREEN_PAD, SCREEN_MUSIC, SCREEN_STATS, SCREEN_ACCOUNT, SCREEN_PICK /* the eight weapons of a race */, SCREEN_CONTENT /* what was found on this computer */ };
extern char g_home[260];                                  /* the program's folder; "" = keeps no files */
extern float g_lap_km;                                   /* length of the track that is loaded */
int  menu_laps(void);

int  menu_init(const char *game_dir);                    /* lists, pictures, fonts; after draw_init */
void menu_cars(void);                                    /* reads the list of cars again */
void menu_n1_folder(const char *dir);                    /* another folder of N.I.C.E. 1 ("" = found by itself: GOG, Steam): tracks, cars, saved */
int  menu_paints(int car);                               /* how many paints in the chosen look, and one of them */
int  menu_paint(int car, int paint);                     /* as n2d_driver wants it */
int  menu_car_index(const char *dir);                     /* -1 = not there */
int  menu_paint_lot(int car, int paint);                 /* an opponent's: final game or, if wanted at all, the demo's look by lot */
void menu_open(int screen);
int  menu_key(int key);                                  /* each returns what the program has to do */
int  menu_mouse(int x, int y, int w, int h, int click);
void menu_wheel(int lines);
extern const char *g_film_now;                           /* file of the clip that runs */
void menu_film(int w, int h, int tex, float u, float v, int fw, int fh);
void menu_draw(int w, int h);                            /* window size */
void menu_hud(int w, int h, const char *text);           /* a line of text at the top right */
typedef struct { int alive /* death match: cars left */, place, cars, lap, laps, gear; float speed, rpm, left, time, last, best, record, heat; int nitro, event, against, parts; float temp; float delta; const char *message; int hunt; float lost, wait; } menu_dash;    /* against a ghost: delta seconds behind it */    /* heat: < 0 = no nitro */
void menu_race(int w, int h, const menu_dash *d);        /* what the driver sees; left: seconds until the start */
typedef struct { float x, y; int kind; } menu_dot;       /* place in the map picture, 0 .. 1; kind 0 other car, 1 out or through, 2 own, 3 the fox */
const char *menu_open_what(void);                       /* a folder or an address, "" = none */
void menu_track_map(int tex);                           /* before menu_draw: the map for the lobby, -1 = none */
void menu_map(int w, int h, int tex, const menu_dot *dot, int n);
void menu_mirror_size(int w, int h, int *mw, int *mh);   /* in window pixels */
void menu_mirror(int w, int h, int frame);               /* DRAW_MIRROR in its frame; frame: the picture Display.TGA */
void menu_name(int w, int h, float x, float y, const char *name, float a);          /* x, y: -1 .. 1 of the window */
void menu_weapon(int w, int h, const int slot[3], float left, int active, int icons, int parts);  /* tuni.TGA, Display.TGA; race_items */
void menu_cross(int w, int h, float x, float y, int locked, int parts);      /* -1 .. 1 over the picture */
void menu_damage(int w, int h, int body, int parts, const float *damage, int flat, float now);          /* 9 values; shadow_.tga, Display.TGA; seconds */
void menu_arrow(int w, int h, int tex, int sign, float over, float a);              /* see race_arrow; tex: pfeile.tga */
typedef struct { char name[24], car[48]; float time, best; int mine, out; } menu_result;     /* time 0: not finished; out 2: the fox, caught; 3: not out of a death match */
void menu_results(const menu_result *r, int n, const char *problem);     /* for SCREEN_RESULT and SCREEN_FAILED */
int  menu_catching(void);                                /* 1: the next key is for SCREEN_KEYBOARD, 2: the next gamepad input for SCREEN_PAD */
void menu_caught(int code);                              /* that key or input; 0 = cancel */
int  menu_typing(void);                                  /* letters go into a name: menu_char */
void menu_char(int c);
void menu_arcade(void);                                  /* track, car and conditions as the arcade game allows them */
void menu_lan_set_rules(int kind, int races);
void menu_lan_rules(int *kind, int *fox, int *races);    /* host: what is raced; fox: 0 in turn, else seat + 1 */
int  menu_lan_game(void);                                /* which of lan_games was chosen */
void menu_lan_set_word(const char *word);
const char *menu_lan_word(void);                         /* the password typed, "" = none */
int  menu_lan_seat(void);                                /* MENU_REMOVE: whom */
const char *menu_lan_name(void);                         /* the player's name */
void menu_lan_step(void);                                /* every picture in a lobby: own seat and, for the host, the choice are up to date */
int  menu_lan_borrow(void);                              /* client: the host's choice becomes g_set until menu_lan_return; 1 = other track */
void menu_lan_return(void);                              /* the player's own settings are back */
int  menu_hunter(void);                                  /* the role chosen for the career's hunt */
int  menu_special(void);                                 /* its track and conditions; class of the cars, 0 = none on offer */
void menu_career(void);                                  /* track, car and conditions of the next race of the career */
void menu_new_career(void);
int  menu_screen(void);
void menu_career_cheat(int word);                        /* cheat.h CAREER_*; -1 nothing */
void menu_after_career(void);                            /* the news of career_done above the standings */
const char *menu_new_arcade(void);                       /* what was chosen on SCREEN_SIGN; a problem or NULL */
void menu_after(int what, const int *fresh, int nfresh);  /* of arcade_done, for SCREEN_PLACES */
void menu_note(const char *text);                        /* one more line below the results */
void menu_saved(int how);                                /* 0 not yet, 1 saved, -1 that failed */
int  menu_shows_car(void);                               /* the scene should show the car, not the track */
const char *menu_replay(void);                           /* the file chosen with MENU_REPLAY */
void menu_picture(int w, int h, float y, float bw, float bh, int tex, float a);   /* centred, in the 720 units high */
#ifdef N2_MOVIE
float menu_movie_wide(int w, int h);
float menu_movie_text(int w, int h, float x, float y, float size, int align, int title, const char *s, const float *rgb, float a);   /* align 0 left, 1 middle, 2 right; width */
void menu_movie_box(int w, int h, float x, float y, float bw, float bh, int tex, const float uv[4], const float rgba[4]);              /* tex -1: colour only */
#endif
void settings_load(const char *file);
int  settings_put(const char *name, int n);              /* 0 = no such setting */
void settings_save(void);
extern char g_game_dir[260];                             /* kept in the settings file */
#endif
