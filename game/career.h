/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - the championship (docs/career.md): three classes with a league each, money, cars, tuning, repairs, a sponsor and twelve keys.
 * Prices, prizes and clips come from the player's nice_2.dat. One running career in opennice.car beside the program. */
#ifndef N2_CAREER_H
#define N2_CAREER_H

enum { PART_ENGINE, PART_TYRES, PART_BRAKES, PART_SUSPENSION, PART_BODY, PARTS };       /* the original's numbers (AStufe...); the race reads part k at driver +0x4a + 2k */
typedef struct { char car[32]; int paint, part[PARTS], nitro, km, wear[12], hired; } career_car;   /* part: level 0 .. 5; wear: percent, by the engine's twelve damages */
typedef struct { char dir[24], level[24]; int weather; } career_race;
typedef struct { char track[40]; int place, points, standing, prize; } career_race_done;          /* a race of the season, as the table SpielerSaison of the original */
enum { BOOK_BUY, BOOK_SELL, BOOK_TEST, BOOK_TRAVEL, BOOK_REPAIR, BOOK_TUNE, BOOK_NITRO, BOOK_ARMS, BOOK_ARMS_SOLD, BOOK_PRIZE, BOOK_SPONSOR, BOOK_BONUS,
       BOOK_SERIES, BOOK_SPECIAL, BOOK_HUNT, BOOKS };
typedef struct { int kind, cls, amount; char what[40]; } career_booking;                        /* a line of the account, as the table Kontoauszug */
enum { TALLY_RACES, TALLY_WINS, TALLY_PODIUM, TALLY_PRIZE, TALLY_SEASONS, TALLY_TITLES, TALLY_OUT, TALLIES };
typedef struct {
    int league, next, season;                            /* league 0 .. 3; next: how many races are driven */
    int placed;                                          /* races that count for the sponsor */
    int paid;                                            /* the sponsor's contract bonus of this season is paid */
    int points[8], grid[8];                              /* driver 0 is the player */
    char rival[8][32], name[8][20];
    career_race plan[16];
    int series;                                          /* the race outside the championship before the next one is driven */
    int ko, out[8];                                      /* ko: 1 knock-out, the last of every race is out, + 2 with weapons; out: the place he got, 0 = still in */
    career_race_done now[16], before[16];                   /* the races of this season and of the one before */
    int nnow, nbefore, best;                             /* best: the best final place, 0 = none yet; seen with the league of best_league */
    int best_league;
} career_class;
typedef struct {
    int on, races, money, str[4], sponsor, keys, use[4], at; /* at: the row of StreckenDB of the last race (transport costs); str: the opponents' strength of the classes 1 .. 3 and of all other cars, as n2game.opt +0x18 (dynamic difficulty); keys: a bit for class * 4 + league; use: car, -1 none; [3]: the weapon car (class 9), only for the death match */
    career_class c[3];                                   /* Premium, Classic, Bonsai */
    int ncar;
    career_car car[16];
    int special;                                         /* a special race on offer: row of SpecialTrophys + 1, 0 = none */
    int item[22];                                        /* weapons and accessories by the engine's number: ammunition + 1, 0 = not bought (the store) */
    int set[3][8], active;                               /* three sets of eight places (item + 1, 0 = empty), the one for the races (player +0xf0 .. +0x1b0) */
    int driver;                                          /* the player's figure: row of FahrerDB */
    career_race where;                                   /* its track */
    career_booking book[64];                             /* the newest last */
    int nbook;
    int tally[TALLIES];                                  /* of the whole career */
    career_car used[80];                                 /* the dealer's used cars (N2_FAHRZEUGMARKT1, at most 80) */
    int used_age[80], nused, market;                     /* age: races on offer; market: filled once */
    unsigned seed;
} career_game;
typedef struct { char name[40]; int price, ammo, full, rivals; } career_item;      /* ammo: price of one shot; full: how many fit in; rivals: they use it, too */
typedef struct { char name[24], slogan[80]; int basic, win, second, fourth, bonus, place, share, standing; } career_sponsor;

extern career_game g_car_game;
extern int g_class;                                      /* the championship that is looked at, 0 .. 2 */
extern char g_career_news[6][96];
extern int g_career_nnews, g_career_ended;               /* ended: the race was the last of a season */

int  career_load(const char *file, const char *game_dir);              /* 0 = the career is not possible: no nice_2.dat */
int  career_possible(void);
void career_new(int races, int driver, int ko, int league);
void career_cheat(int word);                              /* cheat.h CAREER_*: what changes the career; + 100: LISELOTTE in the weapons */
int  career_races(const career_class *c);                /* of the season */
int  career_left(const career_class *c);                 /* drivers still in */
void career_mode(int ko);                                /* before the first race of a season */
int  career_drivers(void);
void career_driver(int driver);                          /* another figure; a rival who had it takes the old one */
int  career_who(int k);                                  /* driver k of the class: row of FahrerDB, -1 = unknown */
void career_about(int driver, const char *column, char *out, int size);
int  career_price(const char *car);                      /* 0 = not for sale */
int  career_fact(const char *car, const char *column);   /* of AutoDB */
int  career_worth(const career_car *c);                  /* when it is sold */
int  career_repair_cost(const career_car *c);
int  career_part_cost(const career_car *c, int part);    /* the next level; 0 = there is none */
int  career_nitro_cost(const career_car *c);
int  career_set_cost(const career_car *c);               /* all parts one level up at once; 0 = all at 5 */
int  career_set(int car);
/* each returns 1 when done; without enough money Eddi says so */
int  career_buy(const char *car, int paint);
int  career_used_count(const char *car);                 /* used ones of this car at the dealer's */
const career_car *career_used(const char *car, int n);   /* the n-th of them */
int  career_used_price(const career_car *c);             /* 0x48eed0 with Kauf% 90 */
int  career_buy_used(const char *car, int n);
int  career_sell(int car);                               /* a hired one goes back */
int  career_fee(const char *car);                        /* 1 % of the price: a test drive, or the hire for one race */
int  career_hire(const char *car, int paint);
int  career_test(const char *car);                       /* pays a test drive */
int  career_repair(int car);
int  career_tune(int car, int part);
int  career_nitro(int car);
int  career_goods(int item, career_item *t);             /* 0 = is not sold; items 0 .. 21 */
int  career_armed(void);                                 /* how many the player has, at most 8 */
int  career_load_cost(int item);                         /* what filling it up costs */
int  career_set_next(int set, int place);                /* the next of the store not yet in the set, then empty */
int  career_arm(int item);                               /* buys it loaded, or fills it up as far as the money goes */
void career_rival_arms(short load[22]);
int  career_sponsors(void);
void career_offer(int sponsor, career_sponsor *s);       /* amounts for the class that is looked at */
int  career_sign(int sponsor);
int  career_may_sign(void);                              /* without a sponsor, or before the first races of the season */
career_car *career_mine(void);                           /* the car for the class, NULL = none */
career_car *career_weapon_car(void);                     /* bought or hired at the dealer's, for the death match; NULL = a lent one */
int  career_strength(int index);
double career_prize(int league);                         /* factor of the prize money */
int  career_standing(int driver);                        /* from 1 */
/* the race is over: places from 1 (0 = was not there any more), names, points of the player's laps (docs/career.md), laps; out: 1 wrecked, 2 given up */
void career_season_end(void);                            /* before its last race: the others drive the rest alone */
void career_done(const int place[8], const char *const name[8], int lap_points, int laps, int out, int km);
int  career_special(char *name, int size, int *klass);   /* the prize money of the race on offer, 0 = none */
int  career_death(void);                                 /* it is a death match, with a lent car of class 9 */
int  career_hunt(void);                                  /* the race on offer is a fox hunt, 2 = with weapons */
void career_hunt_done(int fox, int won, int laps, int out, int km);     /* fox: the player was it */
double career_pot(int laps, int series);                            /* the prize money of a race of the class, on the track of career_track() */
void career_track(const char *level, int way);           /* the track of the next race; way as the setting "reversed": 1 reversed, 2 mirrored */
int  career_share(int pot, int points, int laps, int n, int klass);     /* a driver's money of a race paid by the laps (0x488faf) */
void career_series_done(int place, int lap_points, int laps, int out, int km);
void career_special_done(int place, int lap_points, int laps, int out);
void career_show(const char *path);                      /* a clip the player asked for, whatever the settings */
void career_remarks(void);                               /* Eddi, when the career or the workshop is entered */
void career_shop_remarks(void);
void career_place_clip(int place, int out);              /* out: 1 wrecked, 2 given up */
void career_clip(const char *group);                     /* one of EddiDB's group, or a file if it has a dot */
void career_answer(const char *name);                    /* Eddi's clip of a message (table Requester) */
int  career_next_clip(char *path, int size);             /* 1 = this one is to be shown now */
char *career_money(char *s, int n);                      /* with points between the thousands; s: 16 */
void career_save(void);
const char *career_track_title(const char *dir, const char *level);

#endif
