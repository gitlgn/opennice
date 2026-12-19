# Feature checklist

What the original offers the player, and whether `opennice.exe` has it. A printed manual has not turned up
as a file (nothing in the game folder; the GOG version comes without extras). This list follows what
the game folder does describe:

* `Readme.txt` (German version): "additional chapters to the manual", all race options and the keys in the race;
* `v104.txt`: changes up to 1.0.4 with the rules of the championship;
* `readmetp.txt`: the Tune-Up and the full version;
* the menus themselves: [menus.md](menus.md).

Status: **yes**, **part**, **no**. "Engine" = the rules are ported, but nothing in the program leads to them yet.

## In the race

| Original | Key | Status |
|---|---|---|
| Change camera | F1 | yes: chase, car in sight (`#VCAM` 4, 5), free road (`#VCAM` 2, 3); also key V. No dashboards, neither has the original |
| Change the key assignment | Controls menu: 14 actions, `Key:` and `Joy:` | yes: Settings, Controls, keyboard and gamepad each on a page of their own; two keys or inputs per action, triggers and stick directions too; kept in `opennice.ini` as `keys_*` and `pad_*` |
| Map of the track | F2 | yes |
| Rear-view mirror | F3 | yes |
| Names above the drivers | F4 | yes |
| Change control device | F5 | not needed: keyboard and gamepad both work at any time |
| Arrows that announce curves | F7 | yes |
| Displays on and off | F8 | yes |
| Reverse by braking, forward by throttle | F9 | yes, a switch in the controls menu instead of the key |
| Trees can be hit or not | F11 | yes, in the race options |
| Car set-up in training, time attack or at the pit stop | F12 | yes: springs, gears, tyres; at the pit stop only while standing there |
| Automatic or manual gears | | yes |
| Horn | | yes |
| Pit stop: tyres, fuel, repair | F12 | the engine does it while the car stands; as in the original (since 1.0.2) the player can only open the set-up there |
| Damage slows the car, bursts a tyre, ends the race | | yes, with the damage display; dents (0x427b80) since they were found, also in replays, a switch under the picture settings |
| Weapons and other items | fire, next, last | yes: menu entry, display, sight, everything they leave in the world; bought one by one in the career; in a quick race and over LAN off, all, or eight chosen (own) |
| Force feedback | | gamepads shake (strength in the menu); no wheels, no pull on the steering |

## Race options

| Original | Status |
|---|---|
| Laps or distance | yes |
| Day, night, rain, snow, or a random one of those allowed | yes; fog, evening, morning and rainy night are new |
| Nitro boosters for all | yes |
| Warm-up | yes, a switch in the race options (off by default): laps alone directly before the race, F12 for the set-up, Esc starts the race. Not in LAN games. The readme of 1.0.0 says that it was removed, the update 1.0.2 brought it back |
| Gravity and grip | yes |
| Real or changed performance of the cars | yes |
| Track sounds, music, radio messages | yes; music: instead of the CD in the drive, the soundtracks of N.I.C.E. 2 (the game's `Music` folder, else Steam) and N.I.C.E. 1 (Steam) by lot, each title on or off, and a folder of the player's own (WAV, MP3, WMA, M4A, FLAC); without any of them no music |
| Opponents wait for a player far behind | yes, can be switched off, as in the original: [rule](#opponents-wait) |
| Difficulty fixed or following the player | quick race: one strength; career: the original's dynamic rule per class |
| Record the race as a replay file | yes, on request after the race, in a format of its own (.n2r) |

### Opponents wait

The original's rule (ranking 0x427520, option 0x2000), unchanged in opennice: it works only while the player is in the very last place. When the next
car is more than 600 m ahead, no opponent plans to go faster than 200 km/h; the limit falls evenly to 40 km/h at 1500 m and more, and is gone as soon
as the gap is below 600 m again. Never in a fox hunt or a death match.

On by default, in opennice too ("Race options", for quick race, arcade game and career). In the original, 1.0.0 offered it for every kind of race; since
the update 1.0.2 it cannot be set in multiplayer games any more. The rule knows only one player, so opennice leaves it out of LAN races as well.

## Kinds of race and everything around

| Original | Status |
|---|---|
| Single race | yes |
| Championship: three classes, leagues, knock-out, fox hunting, prize money, sponsors, tuning, repairs, buying and test-driving cars, twelve keys as the goal | part: classes, leagues, prize money, sponsors, tuning, repairs, buying and selling, keys, clips, special races, knock-out, fox hunting (also as a quick race), ladder of the leagues as a picture, 29 drivers with their pictures, weapons to buy, test drives, hired cars, race series; the season can be ended early; no calendar or transport (docs/career.md) |
| Training, time attack with ghost | yes: best lap (endless training) and best race, ghosts of the own car or the best of all cars; a saved original ghost cannot be loaded |
| Arcade game: 4 levels, points, cars to win, weapons in class 9, Hall of Fame | yes |
| Death match | yes: quick race and special race of the career |
| All-class race | yes: "all classes" for the opponents |
| Multiplayer up to 8 | LAN: yes (multiplayer.md), all kinds of race, several races with points; online later |
| Tracks the other way round and mirrored (n2_arc) | yes, all 30, also both at once |
| (new) Cars, names and paints of the 1998 demo | yes, from the player's own copy of the demo; the demo's looks follow the paints of the final game in the same row; opponents get one of the two looks by lot |
| (new) Score card beside the car choice | yes: power, top speed, 0 - 100, brakes and grip as bars, with maker, year, weight, drive and gears, from the table `AutoDB`; quick race, training, arcade game, career and dealer, when the window is wide enough |
| Replay archive | yes: play; no editing |
| Records and statistics | best laps per track, direction and car; career: statistics and account (own form, see [career.md](career.md)) |
| Eddi's clips | all 194 films can be watched, with N.I.C.E. 1 also its films and shop animations; he speaks up in the career and, if wanted, everywhere; tips on request |
| Car and track editor | out of scope |

## Cheats

Found in the code of the German 1.0.4 build; the same five words stand in `n2_arc`, `n2_std`, `n2_lite` and both network programs. The window
procedure (0x455330 in `n2_arc`) adds the virtual key of every key pressed to a buffer and compares it with the words of the table 0x46f688;
a key that is the beginning of no word empties the buffer, so a word has to be typed in one go (Shift or a function key in between spoil it).
It works in the menus and in the race. The words set bits of 0x4d4658, which only lives in memory: after a restart all are off.

| Word | Bit | What it does in the original | opennice |
|---|---|---|---|
| IMPACT | 1 | endless ammunition for every car that has weapons: an item that runs out is ready again (0x4448ad, 0x444ac6; ported long ago in `engine/items_ai.c`) | yes, at once, also in the race that runs |
| MACHTHREE | 2 | at every race start the player's driver gets the car code `CHEAT` (0x4231e5): the car of the folder `Autos\cheat`, "FUNNY CAR", a dragster under the body of a coupé, 4100 hp in `AutoDB`. This is the only way to it: no menu and no table offers it | yes; the paint chosen stays if the car has it |
| OVERKILL | 8 | once, at the start of the next race (right after the session start, 0x41edc1): weapons on (option 0x40) and the full load for the player alone (0x44a1d0), then the bit is cleared | yes |
| ALLOFF | | all bits off | yes |
| BUGGYBOY | 4 | the developers' keys, below | the useful ones |

BUGGYBOY in the race (0x41f4e1, keys as characters, upper or lower case): **W** repairs the car in view (damage and the flags 0x38000; not in a death
match), **A** the computer drives (0x4ab8c0 = -1) or the car in view is driven by hand again, **G** the next car in view, so that A takes over
another car, **9** / **6** opponents' strength +1 / -1 %, **I** a line of numbers, with it **7** / **4** and **8** / **5** change two values of
the car type and compute it again, **P** a picture of the screen, **K**, **O**, **D**, **/**, **\***, **+**, **-** small switches and timers of the
developers, **V** stops the race (not in a network game). In replays **P** and the space bar; in the menus it writes `Autos.log` and `strecken.log`,
and in a network game it lets the host choose the starting places ("Select Pos..."). opennice has W, A and 9 / 6; the camera, pictures and pause are
there anyway.

Also found, without a way to it: the table `SV` of `nice_2.dat` has a column `WertbeiCheat` (starting money 800 000 instead of 200 000, sponsors'
factors 50 and 100 instead of 8 and 16), but neither `n2_std.exe` nor `nice_2.dat` names that column anywhere else; `n2_std` only shows the line
"CHEATS: NOT HERE MY FRIEND". The career front end of `n2_std` has more words, which are not stored as text: each is a small state machine that
compares one lower-case letter after the other (0x51ff90 .. 0x5206xx, state in 0x65f560 .. 0x65f57c), fed by the character messages of one screen each:
CARINFO (dealer, 0x4beec2), CLEMENTINE (sign-on, 0x4bd151: opens the league switch that otherwise comes only after "master of all classes"),
HILDEGARD (0x4beb66: +250 000 $ for the player), LISELOTTE (workshop 0x4ee381: all parts at level 5 and nitro, free, 0x5320e0; also in the set-up
0x4f32f3), ARMANDA (choice of a new championship, 0x499da0: each class one league higher, at most 4), LIKEPAMELA (main menu 0x4ec5cb: the same full set as
LISELOTTE) and MCCOY (game options, 0x51af7d: the four difficulty sliders). NALICE is in none of the files.

What they do in detail: CARINFO opens the `LOGWINDOW` with the car's numbers (repairs, condition, sale, buying and new price, for each part level, damage,
repair cost and worth, two performance indices; 0x4bef60 .. 0x4c0cbf). CLEMENTINE sets the game's progress +0x1c0 to 4 (2 = "MeisterAllerKlassen", 0x465a62),
which shows the button `SubD-LigaSwitch` on the sign-on screen; each press moves the start league +0x1c4 one on (wrapping) and gives it to all classes
(0x4bd412). LISELOTTE in the weapons' set-up `ZSAbstimmung` sets the load of every slot to 99 (0x4f3303 .. 0x4f3424). MCCOY enables the four sliders of the
game options: the first is the fixed strength (+0x58, the same for the three classes), the others show the dynamic strengths of the classes (+0x18 .. +0x20);
their values are never read back (0x51b5d0), so it only shows them.

opennice (`cheat_career_key`, `menu_career_cheat`, `career_cheat`): all seven, each on the matching screen (dealer, new career, dealer, workshop and weapons,
standings, career menu, race options). Differences: CARINFO and MCCOY switch rows on the screen instead of a window and the sliders; CLEMENTINE gives the new
career a row "League" (Rookie .. Master); LISELOTTE's 99 shots go to every weapon owned, as opennice has no sets of weapons. HILDEGARD is booked as prize money.

opennice (`game/cheat.c`): the same buffer and words, but a word typed again switches its cheat off, and keys held down do not count twice. A note at
the top right says what happened; the log names every word. Cheats only work in races on one computer: in a LAN game they are ignored, so the race
stays the same on every computer. A race changed by a cheat sets no best lap and leaves no ghost; the arcade game and the career take their result
as the original does.

The Funny Car itself is in every car list of opennice, since all folders of `Autos` are. By the owner's decision it is only for people: it is never an
opponent or drawn by lot (quick race, arcade game, career and its special races, computer drivers in a LAN; with "the same car" and the Funny
Car the opponents come from its class), and in a LAN only when the host allows it. In `n2_arc` it is loaded like every other car folder (0x42e1bd)
and the car list (0x406e70) has no exception for it; whether the original ever draws it as an opponent was not tried.
