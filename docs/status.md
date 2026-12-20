# Where the project stands

Last updated 2026-12-19 for version 1.0.1. The comparison with the original, function by function, is in
[features.md](features.md), the faults found and fixed in [fixes.md](fixes.md), the parts of the project in
[development.md](development.md).

## Done

| Area | |
|---|---|
| Engine | car physics, computer drivers, race rules, items and weapons of `n2_arc.exe` in C; checked against the original byte by byte on recordings and random states ([hook.md](hook.md), [porting.md](porting.md)) |
| Picture | all tracks, also reversed and mirrored, all cars, weather, night, lights, shadows, light beyond white, mirroring paint, shafts of light, light in the room (beams through openings), haze, light of explosions, grass, wind, motion blur, calm edges far away, eye adaptation in tunnels, mud and rain on the cars, spray, heat shimmer, film look of the TV cameras, relief of rock and road, HD textures out of the folder hd (also the N1 tracks), smoke, sparks, tyre marks, TV cameras ([renderer.md](renderer.md)) |
| Sound | cars, track, music of N.I.C.E. 1 and 2 or of an own folder, stereo to 7.1 |
| In the race | map, mirror, names, curve arrows, dials, damage display; keyboard, gamepad with vibration, both with keys of the player's choice; with several gamepads the one used last drives, or the one chosen |
| Kinds of race | quick race, training, time attack with ghosts, arcade game, fox hunting, death match, career: all the original has for one player |
| Around it | the German and the English game (*BreakNeck*, both 1.0.4), menus in German and English, replays, best laps, tour of a track, cars of the 1998 demo, a score card of each car, the original's cheats, also the seven of the career ([features.md](features.md#cheats)) |
| N.I.C.E. 1 | the three cars (Impala, Mustang, Hellcat) in every car choice and as opponents in a quick race, driving on N2's physics with values after the owner's rule ([formats.md](formats.md#n1-cars-on-n2-physics)), turned into N2's files while they are read out of the player's own N1 folder (`game/n1car.c`); the 12 tracks, and the 13 of the German version's Track Pack, both ways, in quick race, training, time attack and LAN (`game/n1track.c`), with ground where villages and trees hung in the air; the two weapons N2 lacks; its films, shop animations and title pictures |
| Beside it | film mode: a script of shots out of replays, with free cameras, slow motion and fades, into a video with sound; a tool of its own, not in the release ([movie/README.md](../movie/README.md)) |

## Begun

| Area | There | Missing |
|---|---|---|
| Career ([career.md](career.md)) | leagues, points, prize money, sponsors, dealer, tuning, repairs, drivers, clips, special races, knock-out, ladder, weapons to buy, test drives, hired cars, race series, statistics and account | nothing of the rules; transport costs and the calendar are left out on purpose |
| Statistics | best laps; career: races, wins, places 1 to 3, prize money, seasons, best place per class, the course of this season and the one before, the last 64 bookings | records of the opponents, the statistics outside the career |
| Multiplayer ([multiplayer.md](multiplayer.md)), LAN only for now | races, fox hunts and death matches for up to 8 in a LAN, several races with points, visible lobby, check of versions and files; the computer drives for who is gone, way back also after a restart, another computer takes over from the host; encrypted, with a password if wanted; raced on two real computers 2026-12-19 | online |

## Open

Found by the owner, causes not looked into yet:

* N.I.C.E. 1, Swiss2: the ground added below plateaus and trees does not cover everything, and cars fall through it. Known: that ground (`highland` in `n1track.c`) is only in the picture,
  driving does not know it. The places still have to be marked (F6)
* N.I.C.E. 1, Swiss2: computer cars do not get through the loop. Being put further leaves them too little run-up. Known: they are put 8 road points on, some 270 units; other loops not checked
* N.I.C.E. 1, Hellcat: the rear lights float behind the car. Known: N1 keeps its lamps in the exe, ours are placed from the body's box (`LITS` in `n1car.c`)
* N.I.C.E. 1, Moscow 1 (found 2026-12-20): the jump is too difficult, even with the Hellcat, the fastest of the three N.I.C.E. 1 cars. Known: the help over gaps (55 % gravity) is the same
  for every jump; the speed needed here and how the original behaves are still to be measured, the other cars and tracks, too
* N.I.C.E. 1, Malta 1 (found 2026-12-20): after the jump is done, the car is put back too close to the beginning of the jump. To be found out: why it is put back at all after a jump that
  worked, and how much run-up the place needs (the same question as at the loop of Swiss2)
* N.I.C.E. 1 cars (found 2026-12-20): the single race shows the values of N.I.C.E. 2's cars, but none for these three. Known: the card (`card()` in `menu.c`) reads the original's table
  AutoDB, where they are not. Their brakes and grip are in `n1car.c`; power, top speed and 0 to 100 km/h are to be worked out or measured. The demo's cars are to be checked, too

Idea: flames from the Hellcat's jet engine, as in one of the rendered clips of N.I.C.E. 1 (which one is to be found).

Everything of the original that is wanted is at least begun.

## To be thought about

Wishes and ideas; none is begun, each waits for a decision.

* What `n2_arc.exe` (418 KB of code, about 650 routines) still holds that nobody has looked into. Counted again 2026-12-14 (617 routines found as call targets; an address named in `engine/`, `game/`, `tools/` or `hook/` = used, only in `docs/` = described, from 0x45a000 = compiler library): by size 60 % used, 15 % described, 10 % library, 15 % open (142 routines). A named routine is not always ported in every line. The 16 open ones among race, AI and physics (0x41e000 to 0x448000) hold no rule of the race:
  * 0x422f40: the HUD message counts down and is drawn (the message itself is 0x422f20, ported); 0x422fb0: a table of drawing routines is filled
  * 0x431840 / 0x4319b0: `TestMeters`, `TestMeters1`, `TestMeters2` under `HKLM\Software\SYNETIC\HAND\V2`: every metre the player drives is added up (0x437d1b) and kept in the registry, hidden by xor; nothing reads it for the game
  * 0x41e140: the `Source` folder from the registry; 0x41e620 / 0x41e640: moving in a file or a file in memory; 0x42cf50, 0x42cf80, 0x42cfa0: bytes turned round (big-endian numbers of a loader); 0x42dd50: a buffer freed
  * 0x4317a0: every sound buffer is locked and read once (to have it in memory); 0x4386b0: an angle taken between two (wrapped), only for the network (0x438700)
  * 0x425fc0: a turn for the sky (0x4262e0), drawn by our own renderer; 0x42abf1 and 0x446c04 are no routines (bytes inside others that look like calls)
  The other open routines, sorted 2026-12-14 by the Windows functions they call, their texts and who calls them (about 45 KB); none holds a rule of the race:
  * 8 KB at 0x456dc0: a polygon filled in software into a 16 bit picture (RGB 565, 12 bit fixed point), called from the drawing of a track (0x40a810); 10 KB more of Direct3D 6 drawing between 0x40a000 and 0x41e000. Both replaced by our renderer
  * 8.6 KB of widgets of the menus of `n2_arc` (0x44be40 to 0x44fc70, drawn by 0x44de80) and 3.5 KB of its screens (lists of ghosts `Ghosts\*Lap.rpy` and replays `Replays\*.RPY`, times `%02d:%02d.%02d`): replaced by our menus
  * 5.6 KB start of the window, COM and DirectDraw, the modes of the screen (0x450000 to 0x451000, 0x455000 to 0x456dc0)
  * 3.3 KB network over DirectPlay (IPX, TCP/IP, modem, null modem; the session's settings as message 0x11000011, 0x44ace0): our LAN game is our own
  * 3.3 KB sound output: streams, the mixer and the CD's volume (`mixer*`), CD music (`mciSendCommand`), the ambient sounds placed in space (0x452c90 under 0x442130), sound written to `RenderSound\%s.wav`
  * 1.5 KB input: keyboard and joystick read, a key waited for in the controls menu (0x4495f0, with `GetTickCount`); 1.2 KB registry: `Input\Device`, `GegVol`, `MotVol`, `SfxVol`, `SichtWeite`, the counters `Allocs` / `DeAllocs` of the memory
  Described before:
  * drawing over Direct3D 6, about 25 KB: polygon drawing for ground and objects (0x413b00, 0x416a90, 0x417400, 0x419cf0, 0x41adf0 to 0x41d650), queue and states (0x409820, 0x40a810, 0x410710, 0x44d000 to 0x44fd40), sky and sprites (0x4262e0, 0x425d80). Replaced by our own renderer
  * devices, about 10 KB: keyboard, joystick, force feedback (0x448390, 0x449b10), mixer and CD (0x451c90), DirectDraw start (0x450930, 0x450b60), sound streams (0x4513a0). The pull of the steering wheel hides here
  * the original's own menus of `n2_arc`, 25 KB, only described (0x401050 to 0x409180)
  * files: saved replays (0x43c0a0, 0x441910, 0x441cb0), pictures of the screen (0x4501c0), rendered pictures (0x454ee0, 0x455030)
  * texts in the race (0x44b860, 0x44c1c0, 0x44c4e0, 0x44c970)
  * `n2_std.exe` (1.4 MB, mostly MFC and menus) is not counted; open there: how opponents follow the player, the sponsors' factor for Bonsai, the day of the contract bonus, the statistics, the account list
  * files without a known use: `.LOC` of ten tracks, `RQST.N2U`, `RCDUPD.DBC`
* Mirroring paint weaker on matte old cars (the Ente 2CV mirrors the red rocks of Arizona like rust); for now it stays as it is
* Dents: built 2026-12-19 from the original's own routine (0x427b80, in `engine/` all along): hits above strength 11 push the corners of the body in and darken them,
  at most about 3 units on a car of 45. Not built: the wheels knocked out of line by the same hits are driven but not drawn. Corners at one place stay together, the original tears them
* More visible damage than the original's. Tried 2026-12-14 and not taken, the owner did not like the look: the sparks of a live race
  marked up to 8 places of hits per car in its own frame, the original's damage of the chassis (car + 0x514, part 4) gave
  the depth; the body was pushed in there (vertex shader), crumpled (normals bent by a noise), scratched and dull. The
  cars of 1998 have few corners, so the shape hardly changes; the look comes from crumples and scratches. Computer drivers
  had about 1 % chassis damage after 90 s. Replays would need the damage recorded too. A new try needs example pictures
  for the owner first
* Picture presets ("1998 / middle / full / full + HD"), put aside 2026-12-15: after the fix of the car shadows (c5d7ef8) the full picture with 8x smooth edges runs at about 205 fps at 3440 x 1440 on a Radeon RX 9070 XT, and no single switch costs more than 1.5 ms. Presets would only help very weak computers; the switches stay single
* Ray tracing (branch `rt-poc`, not merged): dark corners and far shadows of the sun by rays, see renderer.md on the branch

## To be tried by hand

Multiplayer: WLAN, weapons and N.I.C.E. 1 tracks between two real computers, title pictures switched on in a LAN game. Only driven by the computer so far: fox hunting, knock-out, the special races, championships with weapons, test drives, hired cars, race series, mirrored tracks, death match. Not tried at all: a whole season in one go.

## Left out on purpose

* Calendar and transport costs of the career
* Locked tracks: all are free from the start
* Car and track editor
* Pull on the steering for wheels with force feedback
* Rounder car bodies (tried 2026-12-14): every face of the body as a curved patch (PN triangles, cut into 16), corner
  normals only over faces bending less than 40 degrees, creases kept straight so the patches do not part. Without that
  care hard edges swell into bumps (the rear of the Diablo); with it the cars only get slightly rounder wings and flanks,
  hardly seen from the usual camera, for 16 times the triangles of every car. Not worth it

## The release

* Version 1.0.1 (`game/version.h`: menu, log, the file's properties) and an own symbol in the style of 1998, "N2O" (`game/opennice.ico`, `docs/logo.png`, drawn by `tools/logo.py`)
* `tools/release.ps1` builds and packs `local/release/opennice-<version>.zip`: exe, map, `LIESMICH.txt` / `README.txt` (from `release/`), licence
* Beside it `opennice-HD-<version>.zip`, the HD add-on: folder `hdtool` with Real-ESRGAN-ncnn-vulkan 0.2.5.0 (with its model animevideov3 for lettering) and the model 4x-HDCube, all unchanged and downloaded by the script from their makers' pages, with their licences and `HD-LIESMICH.txt` / `HD-README.txt`
* The README says where to get the game (GOG), the demo of 1998 (Internet Archive) and the soundtracks (Steam, free additions that need the games there), and what the N editions of Windows lack
* Page "Found content" in the main menu (`content_rows`): both games with folder, version and tracks, demo, music, HD add-on; Enter opens the folder or the page where to get it. The README has the same list
* The project's name stands in `game/version.h` (`N2_NAME`, `N2_TITLE`, `N2_WEB`) for everything the player reads; the files are called `opennice.*`. Until 2026-12-19 the project was called opeNice2: on the first start `take_over` in `main.c` copies `opennice2.ini`, `.arc`, `.car` and `.rec`; the old name stays only in the key text of `seal.c`
* First start: the GOG installation (`HKLM\SOFTWARE\WOW6432Node\GOG.com\Games\1238184378`, `path`) is taken without asking; otherwise the folder is asked for
* Start check with a window instead of a silent end: game folder, `n2_arc.exe` of 1.0.4 (German, English or KingSize 1.0.4a), `d3dcompiler_47.dll`, a graphics card of Direct3D 11. Media Foundation is loaded only when there (missing on the N editions of Windows): then own music only as WAV


## Differences from the original

Finer cars (switch, on; `game/refine.c`): bodies and wheels are drawn with 16 times the triangles, curved between the original's corners; lines of the body stay lines. Only drawn: driving and hits use the original's shape. Switched off too, the paint gets better normals than the original's meshes give (no black spots on doors and roofs).

Every package adds its own.

| Area | Original | opennice |
|---|---|---|
| Picture | 640 x 480 and up, light per corner | modern light, shadows, mirroring paint, haze, beams of sunlight in the air, grass, wind, motion blur, edges calmed over several pictures, the eye adapting to the dark, mud and rain on the cars, spray behind the wheels, heat shimmer, film look of the TV cameras, relief out of the pictures, HD textures (optional add-on, made on the player's computer); each can be set to "as in 1998" |
| Programs | two, `n2_arc` and `n2_std`, with menus of their own | one program, one menu |
| Physics | slightly different rounding in the two programs | those of `n2_arc` |
| Tracks | quick race and training: free once driven in the career | all free |
| Career opponents | dynamic difficulty: a strength per class, only clamped to the league | the same; switch "Adapt in the career" (off by default) also moves it after each race: first +10, 2 and 3 +4, 6 to 8 -8 % of the league's span |
| Opponents | one strength per class; 100 % in a fox hunt and a death match | quick race: one setting for all classes, there too (the career keeps 100 %) |
| Conditions | day, night, rain, snow | also fog, evening, morning, rainy night |
| Replays | `.rpy` | reads those, writes a format of its own |
| Career: season | calendar | race by race; special races as an offer after every second race |
| Career: costs | transport | none |
| Career: numbers | | own ones where the original's are not traced: how opponents follow the player, the sponsor's factor for Bonsai cars, when the contract bonus is due |
| Career: driver | chosen at the start, name typed | can be changed at any time, no typed names |
| Career: knock-out | | the season ends at once when the player is out |
| Weapons in a quick race and over LAN | on or off: all cars every weapon | off, all, or eight chosen: each player picks eight (fully loaded, also over LAN, where the host draws the computer drivers' four fixed and four by lot, 0x4a0a60) |
| Career: weapons | only for cars of class 9; their weight is only shown; no sale; a store and three sets of eight, each place its own object and load | for every car; no sale; store and three sets, one weapon in several sets, the load per weapon |
| Career: hired cars | class 9 only, no fee, the firm repairs them | the same; no tuning |
| Career: repair after a race | free if it could be paid, charged (into debt) if not; the first car of the fleet | the same, switch "Repairs after a race paid": paid and only when affordable; the car of the race |
| Career: transport costs | first from the sponsor's rest account | from the money (the sponsor pays at once) |
| Career: test drive | | alone, as long as you like, without damage |
| Career: used cars | new and used offers come and go; how many of a model by rules not yet read in full | new cars always there; used ones as in the original (damage, kilometres, price, 8 races), how many by own rule from the rarity ([career.md](career.md#unlocking)) |
| Career: weapon cars | the dealer sells and hires the six cars of class 9 | the same; one at a time, used only in the death match (else a lent one) |
| Career: race series | on free weekends, with standings of its own | one before each championship race, no standings |
| Career: statistics | screens SAISONSTATISTIK, SAISONVERLAUF (with a chart), KONTOAUSZUG, REKORDTABELLE, profiles of the opponents | one screen "Statistics" (whole career, best place per class, races of this season and the one before as lines, the standing after each race as a chart beside it on wide screens) and an account of the last 64 bookings |
| Fox hunt | | a wrecked fox counts as caught |
| Controls | one device at a time (F5), one key or input per action | keyboard and gamepad together, each assigned on its own; two per action; Esc, F2 to F12 (but F5, F9), Start and the right stick pressed stay fixed |
| Car choice | | a score card with bars beside every car choice, from the original's table `AutoDB` |
| Music | the audio CD in the drive, tracks 1 to 4 | the soundtracks of N.I.C.E. 2 and N.I.C.E. 1 as files (game folder or Steam), by lot, each title on or off; an own folder of music |
| Multiplayer | IPX, TCP/IP, modem or cable; each computer sends the position of its own car | LAN only; one common race for all, only the inputs travel; in a fox hunt somebody else is the fox each time, points also for hunts |
| Mirrored tracks | sounds of the track stay at their old places | they are mirrored, too, and so is the sky |
| Tracks of the list | 30 | also `austria4`, unfinished in the original's files: "Alpine Grand Prix IV (Hidden)", finished by `alps4.c` (reversed twin, racing line, curve hints, trees, rails, pit lane, the mountain below the road, sounds); never drawn by lot in career and arcade game |
| Tracks of N.I.C.E. 1 | not in N.I.C.E. 2 | the 12 tracks of N.I.C.E. 1 (and the 13 of the German build's TRACK PACK, when there) out of the player's N1 folder, both ways, never drawn by lot; its jumps and loops with help in `game/` that N2's physics lacks: over a gap 55 % gravity, a car that falls in put behind it, through a loop driven freely as in N.I.C.E. 1 (gravity there only along the way, N1's in the speedometer's km/h; upside down below 80 km/h the road lets go; the computer drivers do not brake for a loop); too far against the way a car is put back with N1's "Let's try again!" picture (switch "N.I.C.E. 1 jumps and loops", off = plain N2 physics) |
| N.I.C.E. 1: raised ground | land only at height 0; the Track Pack's villages on plateaus and the trees beside high roads (gorges) hang in the air | ground below them, for villages with slopes to the land (`highland` in `n1track.c`; only in the picture, the race reads the track unchanged, so it does not matter over LAN); switch "N.I.C.E. 1 raised ground" |
| N.I.C.E. 1: films and title pictures | in N.I.C.E. 1's menus and while it loads | films and shop animations (FLI) in the list of clips; the title picture of the track (or of N.I.C.E. 1's car) for 3 s before a quick race, training and time attack, any key skips it, never in a LAN; switch "N.I.C.E. 1 title pictures". N.I.C.E. 1's credits are left out (names of people) |
| Several gamepads | | the one used last drives, or the one chosen by its name ("Controller" in the controls; `pads.c`); when that one is not there, the one used last. In the menus all of them work |
| Weapons of N.I.C.E. 1 | not in N.I.C.E. 2 | with weapons "all" (quick race, LAN) every car also has N1's ball bearings (five loads dropped behind, the cars over them keep only a quarter of their tyres' grip for 30 s; chosen after the last item with next/last, dropped with fire; computer drivers drop them on a car close behind) and the crash barrier deflector (a hit from the side while no car is near glances off along the road at 92 % of the speed, without damage; five to ten times). Work after each step of the engine (`game/n1arms.c`), their state in the engine's memory for the LAN; switch "N.I.C.E. 1 weapons". Not with "eight chosen", not in the career. Since 2026-12-16 the bearings are silver balls lying still on the road, as N1's weapon film shows them (N1 itself draws a flat picture): where they lie and how big they are is read from N1's patch (`Objects\kucheln.TBO` on `TXPAGES\sprites.tga`, the player's N1 folder; each bright spot a ball, about 190; without the folder the nails' picture), about 150 × 90 units, lying across the way it was dropped, the cars slide on that oval; `NAGEL.WAV` where a load falls (replays too), `LPMODUL.WAV` where the deflector turns a car (only while driving); the deflector itself is not shown |
| Light on spectators and Corsica's flat cows | sun on one side only: on `austria1` half of the figures get less than 20 % and look black | lit like the plants, from every side, the shadow counted once |
| Eddi | in the career and its dialogs; 30 of his 145 clips are never called | after ordinary races, too, and a list of all clips to watch; can be limited to the career or switched off |
| Street lamps (Australia 1) | always dark | glow in the evening and at night and light the ground (switch "Street lamps", on) |
| Figures and plants | some lie unused in the files | stand in for some of their like on Hawaii, Italy, Corsica; crickets at dusk and night in Austria, Italy, Canada (with "Nature") |
| Cars | | those of the 1998 demo can be added, with new driving values; their looks are further paints of the car, and opponents get either look by lot |
| Cheats | a typed word only switches on, ALLOFF all off; they also work in network games; BUGGYBOY has 19 keys | typed again = off; only in races on one computer, ignored in a LAN; such a race sets no best lap and no ghost; of BUGGYBOY's keys W, A, 9 and 6 |
| Career cheats | seven words, each on one screen; CARINFO a log window, MCCOY enables sliders, CLEMENTINE a button that cycles the start league, LISELOTTE in the weapon sets | the same seven words and screens; CARINFO and MCCOY show rows, CLEMENTINE a row "League", LISELOTTE fills every weapon owned (no sets) |
| N.I.C.E. 1 cars (not in the original) | N.I.C.E. 1's own physics, two wheels a side drawn as pictures, one paint out of 20 to 23 | N2's physics with values from an N2 car of the same kind (owner's rule); a wheel of ten sides with N1's wheel picture on it, one size for all four (the Hellcat's front and rear wheels differ in N1); all 20 to 23 paints (the paint row shows all of a car's paints, N2's cars have 8); lamps placed on the body's box; engine and horn of the template car; not in the career and the arcade game |
| Funny Car (`Autos\cheat`) | loaded like every car; no exception found in the car lists | never an opponent, never drawn by lot; in a LAN only if the host allows it ("Funny Car allowed", off at first) |
