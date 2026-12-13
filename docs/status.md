# Where the project stands

Updated after every package; last: 2026-12-13 (weapons, test drives, hired cars and race series in the career; mirrored tracks; death match). The comparison with the original, function by function, is in [features.md](features.md).

## Done

| Area | |
|---|---|
| Engine | car physics, computer drivers, race rules, items and weapons of `n2_arc.exe` in C; checked against the original byte by byte on recordings and random states ([hook.md](hook.md), [porting.md](porting.md)) |
| Picture | all tracks, also reversed and mirrored, all cars, weather, night, lights, shadows, light beyond white, mirroring paint, shafts of light, haze, light of explosions, grass, wind, smoke, sparks, tyre marks, TV cameras ([renderer.md](renderer.md)) |
| Sound | cars, track, music, stereo to 7.1 |
| In the race | map, mirror, names, curve arrows, dials, damage display; keyboard, gamepad with vibration |
| Kinds of race | quick race, training, time attack with ghosts, arcade game, fox hunting, death match, career: all the original has for one player |
| Around it | menus in German and English, replays, best laps, tour of a track, cars of the 1998 demo |

## Begun

| Area | There | Missing |
|---|---|---|
| Career ([career.md](career.md)) | leagues, points, prize money, sponsors, dealer, tuning, repairs, drivers, clips, special races, knock-out, ladder, weapons to buy, test drives, hired cars, race series | suspension and gearbox as tuning parts (the engine of `n2_arc` knows no levels for them), account list, statistics |
| Statistics | best laps | the rest |
| Multiplayer ([multiplayer.md](multiplayer.md)), LAN only for now | races, fox hunts and death matches for up to 8 in a LAN, several races with points, visible lobby, check of versions and files; the computer drives for who is gone, way back also after a restart, another computer takes over from the host; encrypted, with a password if wanted | a test on two real computers; online |

## Open

Everything of the original that is wanted is at least begun.

## To be thought about

Wishes and ideas; none is begun, each waits for a decision.

* Keys that can be changed
* A score card with a picture (bars or spider) beside the car choice
* "Look" and paint as one row in the car choice; open: what the opponents get then
* The original's cheats
* Soundtrack of N.I.C.E. 1 as extra music, from the player's own copy
* The fourth track of Austria: `Austria.SYN` holds a finished looking `austria4` (LVL, TXI, OBI, an almost empty SND; no TXT, no reversed version) that is not in `Strecken.txt`. A race of computer drivers over one lap works; missing are a name, lists of tunnels and petrol station, reversed direction, sounds, and a rail that leads up into the sky has to be looked at
* More of Eddi's clips: help on request, questions before quitting, the clips of weapons; about 20 clips are in no table of the original
* Graphics package 4: motion blur, calmer edges far away (after the first three packages have been seen in motion)

## To be tried by hand

Multiplayer: two real computers, WLAN, the sounds during such a race. Only driven by the computer so far: fox hunting, knock-out, the special races, championships with weapons, test drives, hired cars, race series, mirrored tracks, death match. Not tried at all: a whole season in one go.

## Left out on purpose

* Calendar and transport costs of the career
* Locked tracks: all are free from the start
* Car and track editor
* Pull on the steering for wheels with force feedback

## Before the first official release

* The list below, complete, in the release notes
* Nothing is published before the owner of the project says so

## Differences from the original

Collected for the release notes; every package adds its own.

| Area | Original | opeNice2 |
|---|---|---|
| Picture | 640 x 480 and up, light per corner | modern light, shadows, mirroring paint, haze, grass, wind; each can be set to "as in 1998" |
| Programs | two, `n2_arc` and `n2_std`, with menus of their own | one program, one menu |
| Physics | slightly different rounding in the two programs | those of `n2_arc` |
| Tracks | quick race and training: free once driven in the career | all free |
| Opponents | one strength per class; 100 % in a fox hunt and a death match | one setting for all classes, there too |
| Conditions | day, night, rain, snow | also fog, evening, morning, rainy night |
| Replays | `.rpy` | reads those, writes a format of its own |
| Career: season | calendar | race by race; special races as an offer after every second race |
| Career: costs | transport | none |
| Career: numbers | | own ones where the original's are not traced: price of the nitro, how opponents follow the player, the sponsor's factor for Bonsai cars, when the contract bonus is due |
| Career: driver | chosen at the start, name typed | can be changed at any time, no typed names |
| Career: knock-out | | the season ends at once when the player is out |
| Career: weapons | only for cars of class 9; their weight counts | for every car; no weight; they sell for 60 % |
| Career: hired cars | only some cars, the firm repairs them | every car at the dealer's; no tuning |
| Career: test drive | | alone, as long as you like, without damage |
| Career: race series | on free weekends, with standings of its own | one before each championship race, no standings |
| Fox hunt | | a wrecked fox counts as caught |
| Multiplayer | IPX, TCP/IP, modem or cable; each computer sends the position of its own car | LAN only; one common race for all, only the inputs travel; in a fox hunt somebody else is the fox each time, points also for hunts |
| Mirrored tracks | sounds of the track stay at their old places | they are mirrored, too, and so is the sky |
| Cars | | those of the 1998 demo can be added, with new driving values |
