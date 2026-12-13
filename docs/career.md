# The championship (career)

Rules of the original's career as read from `n2_std.exe` (German GOG 1.0.4, addresses below) and the tables of `nice_2.dat` (`tools/std_menus.py`,
[formats.md](formats.md)). The program reads all amounts from the player's own file; the numbers here only explain the formulas.

## Race weekends

* Three championships run side by side, one for each class: Premium (1), Classic (2), Bonsai (3). 8 to 16 races each, "placing" or "knock-out" mode. Every class has
  a league of its own: Rookie, Amateur, Pro, Master.
* **Points** for places 1 to 6: 10, 6, 4, 3, 2, 1 (0x488de2).
* **Laps**: option "laps" or a distance: length / track rounded, 3 to 20 (0x47eb10).
* **Prize pot** of a championship race (0x488640): `SAISONPRAEMIEFKZ<class>` / (races + `RENNENPLUS`) x laps / 3, then (0x489740) x league factor
  (`FAKTORROOKIE` .. `FAKTORMEISTER`) as a share: pot x (1 + value of the class x factor / 100). Which value of the track object this is (+0x58 + 4 x class,
  0x494d10) is not traced yet.
* **Who gets what** (0x488ec0): a driver's share of a championship race is his points of the laps / (laps x (1 + .. + n)): every lap gives n points to the first and
  1 to the last of n cars. The other kinds of race pay 11, 7, 5, 4, 3, 2, 1, 1 parts by the final place; the fox hunt 90 % to the side that wins and 10 % to the other.
* **Opponents** (0x47e360): strength between `GSMIN` and `GSMAX` of the league (R, A, P, M).
* **Season end** (jump table 0x47db08): places 1 to 3 go up one league, 4 and 5 stay, 6 to 8 go down. Going up gives the key of the league that was left
  (`KeyRookie` .. `KeyMeister`); 3 classes x 4 leagues = 12 keys are the goal of the game.

## Money

* Start: `STARTKAPITAL`.
* **Tuning** (0x48ebe0): six parts with levels 0 to 5. A part at level L is worth car price x ((1 + r)^L - 1), r in thousandths (0x5848f8): engine 100, brakes 5,
  suspension 10, tyres 20, body 10, gearbox 10. The change of a level costs the difference.
* **Repair** (0x48ecf0): (car price + worth of the part) x damage % x `RepSatz%` (20 unless set) x rate / 1 000 000, rate (0x584910): engine 35, brakes 5,
  suspension 12, tyres 7, body 25, then 12, 7, 16 for the rest.
* **Sale** (0x48eed0): 90 % of (price + tuning) - kilometres / 2 - repair.
* **Sponsor** (table `Sponsoren`): a basic amount, a bonus for each place 1, 2 to 3, 4 to 5 and a contract bonus at the end of the season when the place asked for was
  reached often enough (0x4966c0). Amounts are multiplied by a factor of the class (`SPONFAKTPREMIUM`, `SPONFAKTCLASSIC`, `SPONFAKTANDERE`) and in the first season by
  `SPONSTARTFAKTOR`.

## Clips

All 194 AVI files are Cinepak (24 bit, 15 frames a second) with plain PCM sound (22050 Hz, 8 or 16 bit, mono; a few without sound). `EddiDB` groups them; one clip of a group
is taken at random. Groups and moments: [menus.md](menus.md), "Video, sound and music triggers".
