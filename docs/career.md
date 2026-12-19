# The championship (career)

Rules of the original's career as read from `n2_std.exe` (German GOG 1.0.4, addresses below) and the tables of `nice_2.dat` (`tools/std_menus.py`,
[formats.md](formats.md)). The program reads all amounts from the player's own file; the numbers here only explain the formulas.

## Race weekends

* Three championships run side by side, one for each class: Premium (1), Classic (2), Bonsai (3). 8 to 16 races each, "placing" or "knock-out" mode. Every class has
  a league of its own: Rookie, Amateur, Pro, Master.
* **Points** for places 1 to 6: 10, 6, 4, 3, 2, 1 (0x488de2).
* **Laps**: option "laps" or a distance: length / track rounded, 3 to 20 (0x47eb10).
* **Prize pot** of a championship race (0x488640): `SAISONPRAEMIEFKZ<class>` / (races + `RENNENPLUS`), cut, x laps / 3, cut; then (0x489740) x (1 + rank x factor / 100), cut.
  The rank is `StreckenRang` of the table `Rekorde` for the track (scenario, variant, `Uhrzeigersinn` = reversed, `Spiegelung` = mirrored) and the class of the cars (0 .. 24; 0x469600
  puts it into the track object, +0x58 + 4 x class, 0x494d10). The factor is the league's (`FAKTORROOKIE` .. `FAKTORMEISTER`, 1 .. 1.6) in a championship race and 1 in every other
  kind, which all go through the same step: race series, special races (`RennPraemien` x laps / 3), fox hunts (`FHRENNPRAEMIEFKZ`) and the death match (not by the laps).
* **Who gets what** (0x488ec0): a driver's share of a championship race is pot x his points of the laps / (laps x (1 + .. + n)), cut: every lap gives n points to the first and
  1 to the last of n cars. In the Premium class the share is then x (1 - `SHWert` / 100) of the car (0x489075); `AutoDB` has no such column, so every car gets -1 (0x48e986) and
  the share is x 1.01. Race series and special races pay the same way (table 0x489464), the death match
  11, 7, 5, 4, 3, 2, 1, 1 parts of 34 by the final place (0x4892a4), the fox hunt 90 % to the side that wins and 10 % to the other.
* **Opponents** (0x47e360): strength between `GSMIN` and `GSMAX` of the league (R, A, P, M).
* **Ending a season early** (`SaisonBeenden`, 0x47c3a0, since 1.0.2): after a question the player is taken out of every race that is left (0x48db50) and the others drive them
  (0x47c40c..0x47c4af), so there are no more points and no prize money; then the usual season end. opennice: a row of the career screen after the first race, with a second Enter in place
  of the question; own: the others' places are by lot (how the original orders them was not read), and in a knock-out championship the player counts as out with the place he has left
* **Season end** (jump table 0x47db08): places 1 to 3 go up one league, 4 and 5 stay, 6 to 8 go down. Going up gives the key of the league that was left
  (`KeyRookie` .. `KeyMeister`); 3 classes x 4 leagues = 12 keys are the goal of the game.

## Money

* Start: `STARTKAPITAL`.
* **Tuning** (0x48ebe0): five parts with levels 0 to 5, by number: 0 engine, 1 tyres, 2 brakes, 3 suspension, 4 body (the columns `AStufeMotor`,
  `AStufeReifen`, `AStufeBremsen`, `AStufeFahrwerk`, `AStufeKarosse`, written by 0x4a20f0..0x4a2352); number 5 has no worth (0x48ec26). A part at level L is worth
  car price x ((1 + r)^L - 1), r in thousandths (0x5848a8, by number): 100, 5, 10, 20, 10, -, nitro 10. The change of a level costs the difference.
  Checked 2026-12-15. The race reads them as the driver words +0x4a + 2 x number, the order of the original's own tuning window (table 0x57d840 in std,
  the same in arc: Motor, Reifen, Bremsen, Fahrwerk, Karosse, Panzerung, Nitro, then the set-up Daempfer +0x58, Uebersetz +0x5a, Profil +0x5c): engine = torque,
  tyres = grip, brakes = brake grip, suspension (+0x50) = the slip term `#GRIP` 1 divided by 1.0 .. 1.5, body (+0x52) = damage of a hit divided by 1 + 0.2 x level
  (0x439a30). Panzerung (+0x54) is read by nothing. There is no gearbox part: "gearbox" and "suspension" of the career menu's set-up are Uebersetz and Daempfer.
  The nitro booster is part 6 with the one level 1 (0x4a30b4): rate 10, so 1 % of the car's price; it counts when the car is sold (0x48f0a9).
* **Repair** (0x48ecf0): nine damage items; (car price + worth of the item's part) x damage % x `RepSatz%` (20 unless set) x rate / 1 000 000, rate
  (0x5848c0) and part by item: 0 engine 35, 1 tyres 5, 2 brakes 12, 3 suspension 7, 4 body 25, 5 none, 6 12 without a part, 7 7 with the suspension's
  worth, 8 16 without a part. The car object holds twelve levels (+0x3c) and twelve damages (+0x6c) beside each other, as the driver record holds the twelve
  tuning words (+0x4a) and the engine's twelve damages (+0x62); at the race's end std writes each damage x 100, cut (_ftol), to driver +0x62 (0x41a7f8), and the career copies level and damage k into item k for k = 0 .. 11 but 6 (0x45e729; km += (distance + 500) / 1000, 0x48f2b0).
  All amounts are whole $: a part's worth is cut (0x48ebe0), a new level costs the whole worth of that level (`PreisNeu<part>` of the save, 0x4a2e1d, paid at 0x531db3; so the levels 1 to 5 of a part cost the sum of their worths,
  while the sale counts only the worth of the level reached), the complete set (`PreisKompSet`, 0x4a2f44) is the sum of these prices and puts every part one level up (0x531f26; a part at 5 stays), sale and used price are pct x (price + worths) / 100 in whole numbers less km / 2 and the repair (0x48eed0, 0x48f040).
  The repair total (0x48e0cf) adds the items 0, 1, 2, 4, 3, 8 and 6, each cut to whole $; item 7 is not in it.
* **Sale** (0x48f040, `Verk%`): 60 % of (price + tuning) - kilometres / 2 - repair. The same with 90 % (0x48eed0, `Kauf%`) is what a used car costs at the dealer's.
* **Test drive** (0x52df4c): 1 % of the price, on a track by lot. opennice: alone and without an end, no damage, no best laps.
* **Hired car**: costs nothing. 0x48f2f0 (`Leihpreis` 10 of 1000, 1 % of the price, split into 80 % `Mietanteil` and 20 % `Vollkasko-Anteil`) only fills the
  columns of the market's table (0x48adee .. 0x48b508); the one function that would charge it (player method 0x4a4210) is never called, and the car's flag
  "hired" (+0x1d) is never set (only cleared in 0x48e5f2 and copied in 0x48f8c1). The firm repairs it after every race, free (0x49e77d); `readmetp.txt`
  speaks of a fee for each race, the program asks none.
  Only the cars of class 9 are hired, and they are only hired: the dealer's list sets the column `Mietwagen` for every car whose class is not 0 .. 3 or 5 (0x48f290 / 0x490520),
  and the deal hires such a car and buys every other one (0x52d559). Own: a hired car cannot be tuned.
* **Sponsor** (table `Sponsoren`, contract object of N2Sponsor 0x495060): the table holds the Bonsai amounts; Classic and Premium get them x `SPONFAKTCLASSIC` (9) and
  x `SPONFAKTPREMIUM` (15), whole numbers (0x4c1fd0 .. 0x4c300d). The basic amount is paid when a class's season begins with the contract (0x4959a0, from N2Saison), a bonus
  after each championship race for place 1, 2 to 3, 4 to 5 (0x495c30). A race counts as good when its place is at most `Rennplazierung` (0x4963a2); the contract bonus is paid once,
  as soon as at least `Plazierungshäufigkeit` % of the season's races (rounded up) were good and the place in the standings is at most `Meisterschaftsplazierung`, checked after each
  race (0x4964cf) and at the end of the season (0x496770). `SPONFAKTANDERE` and `SPONSTARTFAKTOR` only give the computer drivers their money (0x495ae8).

* **Statistics** (own form of the tables `SpielerSaison`, `Saisonverlauf`, `Kontoauszug` and the totals of `Spielmenu`): every change of the money is booked
  (kind, class, amount, car, track, item or sponsor; the last 64 are kept), every race of the championship leaves place, standing, points and prize money (this
  season and the one before), and the career counts races, wins, places 1 to 3, retirements, prize money, seasons and titles. Lines `B`, `H`, `Q` and `T` of
  `opennice.car`; older files load without them.

## Unlocking

* No league locks cars or tracks in the career; only money does (no such check or data field found).
* **Dealer of the original** (object `N2_FAHRZEUGMARKT1`, 0x48bf00): the table `GesamtFahrzeugmarkt` takes every row of `AutoDB` but those of class 0 (vans, tractors and
  the like) and class 5 (bus, Lahm, Funny Car); new and used offers come and go (`Angebotsdauer`, `Seltenheitswert`, at most 80). What is shown (`Fahrzeugmarkt`, 0x48c850) is
  filtered by the buying options: classes 1, 2, 3, 9 and 10 (no car of `AutoDB` has class 10), new, used, price, top speed, power. So the original sells or hires the six
  weapon cars of class 9, too; F1, trucks, monster trucks and karts (4, 6, 7, 8) are only lent for the special races. The opponents get cars of any class but 5
  (`ZuteilAutos`, `Klasse#5`), and the car lists of the quick race leave class 5 out (0x4ddd60). The Funny Car comes only with the cheat MACHTHREE.
  Used cars of the original (0x48c390 after a race, 0x48f830): an offer grows one race older each time and goes after `Angebotsdauer` (8 unless set); the six
  rated items 0 to 4 and 8 get their damage each from its own band, shuffled (two 0-20 %, then 20-30, 30-40, 40-50, 50-99 %), item 7 the same as 3 (both
  the suspension), the parts 0 to 4 a level of 0 to 5 by lot (0x48fa60..0x48fd8c), nitro by lot, kilometres = the used price
  without them x (1 .. 10) / 50; the price is 90 % of price and tuning - kilometres / 2 - repair (`Kauf%`).
  After the ageing each class keeps (its models) / `Geb/Neu` (3 unless set) used offers (0x48c5a9): when there are fewer, the models are put in a random order, those
  with more used offers first (0x490360, comparator 0x490210), and the first ones get one used offer each; when there are more, random used offers of the class go. The
  hired class 9 gets none (0x490520); 80 offers in all. `Seltenheitswert` is only shown (0x48b882). The market is set up at the first look and takes one such step (0x48bf00).
  opennice's dealer: classes 1 to 3 (bought) and the weapon cars of class 9 (hired), every car new, and the used ones as above;
  a used car keeps its paint. Lines `U` (seed) and `O` (age and the car as in `A`) of `opennice.car`. A weapon car (one at a time, bought or hired) drives only the
  death match of the special races, in place of the lent one; it takes no part in the championships, the race series or the fox hunts.
* There is a list of unlocked track variants (0x659488: 12 bytes each, scenario and variant; count +0x960, "all" flag +0x964). Only the track choice of the single race (`IstEinzelRennen`)
  and of the training (`CallingFrom`) asks it (0x5116c1, 0x51183d, check 0x496f10); every other way to that dialog, the calendar included, shows all variants (column `Freischaltung` = "Y").
  A variant is added by the code after a race (0x487000 -> 0x496f60) outside multiplayer (0x659028); the list is kept in `strecken.sav` (name stored backwards, 0x496e10). So: what was driven in the career
  becomes free for single races and training. Not traced: the argument of 0x487000 that skips this (a given-up race?). opennice leaves all tracks free everywhere.

## Knock-out championship

A kind of championship (data field `KnockOut`, names like "Knock Out - Modus", also with weapons and "3x"). After a race the driver on place 8 - races driven is marked as out
(standings entry +0xd0, n2_std 0x4687b9..0x468874); out drivers are left out of the next field. With the flag 0x65902a, which only a single player
game sets (0x4d3638, 0x4d3e75; cleared for several players, 0x4d68e6), the number of races is divided by three; presumably because the three classes take turns. When the player
himself is out, `KnockOutKO` = "Aus": the remaining races of the season are run without him (0x4ba9d1..0x4bab4e: results 0x4651b0, next race 0x465290), then the
dialog `KOGameOver` (0x4bac2e, 0x47c2f6..0x47c371); the season ends as any other.

opennice: choice at the start of a career and, before the first race of a season, in the standings. Seven races; the field shrinks by one; shares of the prize pot go by the cars left
(1 + .. + n). When the player is out the season ends at once and his place decides about the league as in a points season (1 to 3 up); a new season follows. The original runs
the remaining races without him first; for him that changes nothing, as an out driver's place is fixed.

## Death match

Engine mode 4, kind of race 5. Laps do not count; a wrecked car is out (flag 0x20000) and the last one who still drives has won; car +0x4c counts the seconds until then. Weapons work
from 8 s after the start, in all other races from 15 s. The computer drivers choose a victim by the damage it has (0x41fad8, 0x42a0c8). Pot `DMRENNPRAEMIEFKZ9` (90000), not multiplied
by the laps. The original gives weapons only to the six cars of class 9, which are meant to be hired for such races (`readmetp.txt`).

opennice: as kind of race in the quick race, with any car and all 19 weapons; in the career among the special races with a lent car of class 9 that is armed like the others. In the
career the opponents drive at 100 % as in the original (engine 0x46d254 for modes other than 0); own, in the quick race only: the strength setting counts.

## Race series

Kind of race 0 of the calendar ("Rennserie", `N2_RENNSERIE1`): an ordinary race of a class outside the championship, on free weekends, also as "Shoot Out". The pot is that of a
championship race (0x488640, kinds 0 and 1 share the code), paid by the places in the laps, too.

opennice: one such race before each championship race of the class, with the own car, track and conditions by choice, with or without weapons. Own: the limit of one replaces the free
weekends of the calendar; the standings a series has of its own in the original are not there.

## Weapons and accessories

The career menu shows the weapons screen only when it matters (own): in a championship with weapons, while a fox hunt with weapons is on offer, and in the race series when its weapons are on.

In n2_arc a race with weapons gives every car all 19 items with a fixed load (0x44a1d0, option bit 0x40); opennice does the same in quick races and the arcade game. In the career of n2_std they are goods: table
`Tuningteile`, 19 of them with a number in the engine (`NummerdesTuningteils`), with price (2000 to 25000), full load and price of a shot. A player has a store
(`ZSA_InPool`) and three sets of eight places (set s, place k: weapon +0xd0 + 0x20 s + 4 k, load +0x130 + 0x20 s + 4 k), one of them for the races
(+0x1b0, `_NrSetAktiv`); the screen ZSABSTIMMUNG (AbstimmZS.cpp, 0x4f357b .. 0x4f3a13) shows them with the symbols `Abstimm\ZS_Ikons` (44 x 30) and
writes them back. The computer drivers get four fixed ones (tyre repair, mines, rockets, grenades) and four by lot from those with `VerwendetvonGegner`, all loaded (0x4a0a60).

opennice: the same in championships "with weapons" and in the Shoot Out. The weapons belong to the driver and work in every car. The store holds
what is bought; three sets of eight places take from it, and only the set for the races comes along. Own: a weapon can stand in several sets (in the
original each place holds its own object), the load belongs to the weapon, not to the place, and a new weapon goes into a free place of the set for
the races. The screen shows the three sets and the store with the original's symbols (Tuningteile `IconINDEX`, pure blue see-through) right of the
list; a new one comes loaded, what is fired is gone until it is
bought again. Their weight (`Gewicht`) is only shown, as in the original (the shop adds it up for the text `TuneGesGewicht`, 0x4f49cc; the car's
+0x108 beside `AutoGewicht` +0x104 is the money put into tuning, 0x48eba5, not a weight). They cannot be sold, as in n2_std,
whose shop (FTuneZusatz, AbstimmZS) has no sale of weapons.

## Fox hunting

Engine mode 5 (n2_arc has it, only n2_std's menus offer it). The car on grid position 1 is the fox (0x4ab88c); the others may start when the race clock passes 15 s (0x41fbe5). While the
fox is not the first its own clock runs (car +0x48, back to 0 with the lead); at 30 s it is taken out of the race and the race ends (0x4270a5). The fox wins when it finishes as the first
(0x4237a8). A player who hunts starts from the second place (update readme, since 1.0.1). Pot `FHRENNPRAEMIEFKZ<class>` x laps / 3: 90 % for the side that wins, 10 % for the other, shared among the hunters (0x4890d5). "Shoot out" is the same with weapons.

opennice: as kind of race in the quick race, and among the special races of the career with the own car, role by choice; as a hunter from the second place (over LAN the hunters' places are drawn by lot). In the career the opponents drive at 100 % as in the
original; own, in the quick race only: the strength setting counts; a fox out of the race counts as caught; texts for the two clocks, the fox marked in name and map; the Shoot Out has the pot `FHRENNPRAEMIEFKZ9` for all classes (race kind 4, 0x488c06).

## Drivers

`FahrerDB` has 29 drivers: names, nation, age, a saying, a picture (`MSCHAFT\FAHRER_G\portraNN.tga`, 312 x 435) and one of Eddi's clips. The player picks one when signing on
(Anmeldung.cpp, 0x4bbdb0); names are typed in by hand. The figure comes back in the standings (KlassenGegner.cpp, 0x506040, small pictures `gegner\gru_foto`) and in the profiles of
the drivers (Gegnerprofile.cpp, 0x4f895c, with Eddi's clip), not in the list of saved games. The names of n2_arc's opponents are the first names of the same table.

opennice: the figure can be changed at any time, stands beside the career screen and the standings; the rivals of a season are seven others and keep their names in the race.

## Clips

All 194 AVI files are Cinepak (24 bit, 15 frames a second) with plain PCM sound (22050 Hz, 8 or 16 bit, mono; a few without sound). `EddiDB` groups them; one clip of a group
is taken at random. Groups and moments: [menus.md](menus.md), "Video, sound and music triggers".

## What opennice does with it

`career.c` (rules, save file `opennice.car`), `tables.c` (reads `nice_2.dat`), `video.c` (clips), screens in `menu.c`. The front end is not the original's: one screen per class with
"start race", car, workshop, dealer, sponsor and standings; the season runs race by race, without a calendar.

* As read: points, prize pot with the track's rank, shares per lap, strength limits of the leagues, promotion, keys, costs of tuning
  and repair, sale. Parts act through the engine's own driver fields, as the original's tuning window names them: +0x4a engine, +0x4c tyres, +0x4e brakes, +0x50 suspension, +0x52 body, +0x56 nitro, +0x62 12 damages in percent; damage that is
  not repaired goes into the next race.
* Opponents' strength as the original's default "dynamic" difficulty (0x47e080, n2game.opt in [formats.md](formats.md)): a value per class (66, 64, 62 at the start) is clamped
  to `GSMIN`..`GSMAX` of the league before each race and kept; nothing else moves it (the race gives it back unchanged, 0x45e3ba). Other cars (special races, death match) take the mean
  of the three + 1, at least 66. The "fixed" setting of the game options is not offered. The switch "Adapt in the career" (own, off by default) adds the old rule of opennice: after a championship race +10 % of the league's span for a win, +4 for places 2 and 3, -8 for 6 to 8.
* Special races (table `SpecialTrophys`: trucks, monster trucks, karts, 1st class): no calendar, by the user's wish. After every second championship race one of them is on offer, on a track
  by lot, with a lent car; it stays until it is driven or the next offer comes. Prize money x laps / 3 by the places in the laps; no championship points.
* **After every race** (0x487000, N2Rennen): each driver pays the **transport costs** (0x488d90 -> 0x465d30 in mode 1, which does not look at the
  calendar): `TKOSTENPAUSCHALE` (20 unless set) x the column `Szenario<n>` of the StreckenDB row of the driver's place, n the scene of the race's track;
  scene 8 has three columns 81 .. 83 (opennice takes the one that is 0 in the track's own row; the object field +0x10 that picks it is not traced).
  The place is the row of the last race's track (0x4875af), 0 = Arizona I at the start. The player pays them first from the sponsor's rest account
  (+0x1d8), then from the money (0x49e6b0); opennice pays the sponsor's money out at once (basic_pay), so all of it comes from the money.
  Then the player's car is **repaired** (0x49e74c, not in a LAN game for remote drivers): a hired car free; else, when the condition (0x48f1b0:
  100 - (35 engine + 7 tyres + 25 brakes + 16 suspension + 5 body + 12 item 8 damages) / 100) is below 99, with the repair cost k (0x49e7a4):
  if k < money the car is repaired (0x49e7b8), then 0x49e7c3 repairs again and charges k only if that second call still found damage.
  **A fault of the original**: a repair the player could pay is free, one he cannot pay is done and charged, into debt. opennice keeps it (the fault
  is well known) and has the switch "Repairs after a race paid": then it is charged, and only done when the money is enough. The original repairs the
  first car of the fleet (+0x1c0); opennice the car of the race.
* Data: StreckenDB row Arizona I has 0 in `Szenario7` (Germany), Arizona II and III 50: from Arizona I to Germany nothing is paid. Kept.
* Until 2026-12-15 opennice sold four parts and wrote the body's level into +0x50 (the suspension); since then five as the original, save files of before are not read. The cheats: [features.md](features.md#cheats).

### Where else Eddi speaks (`films.c`)

Setting `eddi`: 0 never, 1 only where the original has him in the career, 2 everywhere. What a clip says stands in table `GERMAN`; the numbers follow the clips (`allgem` 738, `geld` 716, `spiler` 722,
`szenen` 728, `tipdtg` 746, `willis` 761, `beend_` 689, `wk_` 680, `m78_` 677, `m456_` 674, `m23_` 671, `m1_` 668, `go_` 686, `spg_` 695), checked by length; for the clips by place (`pl*`) it is unsure.
30 clips are in no table and in neither program. Added places: start and end of the program, first visit of a menu, country of the next race (`StreckenDB`), no money, purchases and sales, after
ordinary and arcade races, a minute without input (twice). Tips use the pieces `rein_01`, `tipdtg*`, `reden_01`, `raus_01`. Settings, "Eddi and the clips" lists all 194.
