# Feature checklist

What the original offers the player, and whether `opennice2.exe` has it. A printed manual has not turned up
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
| Change the key assignment | Controls menu: 14 actions, `Key:` and `Joy:` | yes: Settings, Controls, keyboard and gamepad each on a page of their own; two keys or inputs per action, triggers and stick directions too; kept in `opennice2.ini` as `keys_*` and `pad_*` |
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
| Pit stop: tyres, fuel, repair | | engine; nothing to set |
| Damage slows the car, bursts a tyre, ends the race | | yes, with the damage display; dents are not drawn |
| Weapons and other items | fire, next, last | yes: menu entry, display, sight, everything they leave in the world; bought one by one in the career |
| Force feedback | | gamepads shake (strength in the menu); no wheels, no pull on the steering |

## Race options

| Original | Status |
|---|---|
| Laps or distance | yes |
| Day, night, rain, snow, or a random one of those allowed | yes; fog, evening, morning and rainy night are new |
| Nitro boosters for all | yes |
| Warm-up | no: the original's Readme says that it was removed |
| Gravity and grip | yes |
| Real or changed performance of the cars | yes |
| Track sounds, music, radio messages | yes; music: instead of the CD in the drive, the soundtracks of N.I.C.E. 2 (the game's `Music` folder, else Steam) and N.I.C.E. 1 (Steam) by lot, each title on or off, and a folder of the player's own (WAV, MP3, WMA, M4A, FLAC); without any of them no music |
| Opponents wait for a player far behind | yes, can be switched off |
| Difficulty fixed or following the player | yes; one strength for all classes |
| Record the race as a replay file | yes, on request after the race, in a format of its own (.n2r) |

## Kinds of race and everything around

| Original | Status |
|---|---|
| Single race | yes |
| Championship: three classes, leagues, knock-out, fox hunting, prize money, sponsors, tuning, repairs, buying and test-driving cars, twelve keys as the goal | part: classes, leagues, prize money, sponsors, tuning, repairs, buying and selling, keys, clips, special races, knock-out, fox hunting (also as a quick race), ladder of the leagues as a picture, 29 drivers with their pictures, weapons to buy, test drives, hired cars, race series; no calendar or transport (docs/career.md) |
| Training, time attack with ghost | yes: best lap (endless training) and best race, ghosts of the own car or the best of all cars; a saved original ghost cannot be loaded |
| Arcade game: 4 levels, points, cars to win, weapons in class 9, Hall of Fame | yes |
| Death match | yes: quick race and special race of the career |
| All-class race | yes: "all classes" for the opponents |
| Multiplayer up to 8 | LAN: yes (multiplayer.md), all kinds of race, several races with points; online later |
| Tracks the other way round and mirrored (n2_arc) | yes, all 30, also both at once |
| (new) Cars, names and paints of the 1998 demo | yes, from the player's own copy of the demo; the demo's looks follow the paints of the final game in the same row; opponents get one of the two looks by lot |
| (new) Score card beside the car choice | yes: power, top speed, 0 - 100, brakes and grip as bars, with maker, year, weight, drive and gears, from the table `AutoDB`; quick race, training, arcade game, career and dealer, when the window is wide enough |
| Replay archive | yes: play; no editing |
| Records and statistics | best laps per track, direction and car; no statistics |
| Eddi's clips | all 194 films can be watched; he speaks up in the career and, if wanted, everywhere; tips on request |
| Car and track editor | out of scope |
