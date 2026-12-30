# Native renderer (`game/`)

`opennice.exe` is the start of the real program: it reads the original files itself, draws a track
with its objects, sky and cars, runs races, plays recorded ones and has menus. Plain C and Direct3D 11, nothing but the
Windows SDK. The picture is not meant to be pixel-exact; the light and material rules are the
original's, resolution, filtering and smoothing are modern.

```
game\build.cmd
game\build\opennice.exe                          (menus; asks for the game's folder the first time)
game\build\opennice.exe <game dir> --replay <file.rpy>
game\build\opennice.exe <game dir> --track Austria --level austria1 [--car CODE --paint N]
```

| Key | |
|---|---|
| Space, Left / Right | pause, 5 s back / forward |
| C, V | next car, view (chase, free, from above, the replay's TV cameras if it has any) |
| T | race conditions: day, night, rain, snow, fog, evening, morning |
| W A S D + mouse drag, Shift | free view |
| + / - | render scale 0.25 to 4 |
| F11, Esc | full screen (borderless), pause menu |

`--shot f.tga` draws one picture without opening a window (for checks), `--cam` takes the original's
camera (position, 3 axes, field of view value), `--bench N` times it,
`--menu keys` presses menu keys first (u d l r, e = Enter, b = Esc), `--weather night` etc. sets the conditions, `--view 3` the TV cameras. All options: top of `main.c`.

| File | |
|---|---|
| `data.c` | readers for SYN / SSM, TGA, LVL + TXI + OBI, OIF, car text, RPY |
| `draw.h`, `draw_d3d11.c` | drawing; the only file that knows the graphics API |
| `menu.c` | menus, settings file |
| `steam.c` | where Steam has installed the games and soundtracks |
| `demo.c` | import of the 1998 demo's cars |
| `record.c` | best laps |
| `lan.c`, `seal.c` | finding games, lobby, messages in the network, their encryption |
| `rollback.c`, `netcheck.c` | races between computers ([multiplayer.md](multiplayer.md)) and their test |
| `arcade.c` | rules, saved game and Hall of Fame of the arcade game |
| `ghost.c` | ghosts of training and time attack |
| `nature.c` | grass, the fine surface's picture |
| `films.c` | Eddi's remarks, list of all clips |
| `alps4.c` | finishes the fourth track of Austria while it is read |
| `race.c` | the live race: the engine's memory, the original's tables, input in, recording out |
| `audio.h`, `audio.c` | sound mixer and music; the only file that knows the sound API |
| `main.c` | scene, cars, cameras, window, input |

## Menus

The tree is section 8 of [menus.md](menus.md), as far as there is something behind it: quick race
(track, car, paint, conditions, laps, opponents, strength, damage; race or a tour of the track), results, replays, controls, settings, pause, quit. What is missing is shown greyed.

* The look is the original's: its bars, its two typefaces, its colours and sounds, all read from the
  game folder. New: the list stands over the live track, with the chosen car on the road.
* Arrows, mouse (click, wheel, right button = back) and gamepad (cross or stick, A, B; XInput) do the same.
  Enter goes on, Esc goes back, everywhere. Quitting asks first.
* A chosen track loads 0.35 s after the last key press, so that flicking through the list stays quick.
* German and English; the first start takes the language of Windows.
* `opennice.ini` beside the program keeps the game folder, the race and the settings.
  `--shot` neither reads nor writes it.

## Mirrored tracks

Option +0x18 (0x4d3e2c, then 0x4b2d98), independent of "reversed" (+0x1a, 0x4b2dcc). There are no files for it, the level loader does it. *Checked*: its loops run in the emulator give
the same bytes as `tools/world.py` (austria1, Rustria1, egypt1), and `native_check.py --mirror [--reverse]` compares `engine/world.c` with that.

* Vertices, face normals, road points: x negated. Corners of a face in reverse order (0x42f1a0). Texture coordinates stay, so writing on walls and banners is mirror writing.
* Road frame (0x42eb80): forward is mirrored, right stays right, up is their product. Racing line negated when only one of mirrored and reversed is set (0x42f31a).
* Placed objects: x negated, the rotation stays (0x42f60d): barriers and benches stand a little askew. Plants (`&`) have their mesh mirrored when only one of the two is set (0x42d034).
* Pit lane: the three edges across the road negated and swapped (0x43039a). Sun: x negated (0x40eede). Curve arrows: sign negated (0x421ff9). The start grid is not mirrored.
* Own: the sounds' places are mirrored too (the original forgets them, so they are heard elsewhere), and the sky ball.

The menu has one row with four values (`g_set.reverse`: 1 reversed, 2 mirrored, 3 both). In names of levels a mirrored one has `-m` at the end (`Rustria1-m`): so in `.n2r` files and
ghosts, whose format stays; best laps keep the number in the column of the direction. The flag at +0x38 of an original `.rpy` is read.

## Cars of the 1998 demo

Players who have the free demo (docs/formats.md) can add its cars: the program asks on its first start, later there is an entry in the settings.
`demo.c` takes a zip, a disc image (2048 or 2352 bytes a sector) or `DATA1.CAB`, unpacks it itself (zip, ISO 9660, InstallShield 5, inflate) and writes
only the 21 car folders to `demo1998` beside the program. The game's folder is never changed, nothing from the disc is run, and nothing of it is part of opennice.

* Files under `Autos` that the game lacks are looked for there (`n2d_set_extra`). An entry in the settings hides the cars in the menus; replays still show them.
* **ford** and **vw** are cars of their own. They use the demo's values; what those lack is set in `demo.c`: headlights measured on the mesh, class 2 and 3 with
  the torque scale of that class, grip 28 for the vw as for all cars of class 3 in the final game. Laps of a computer driver on austria1: ford 87.05 s (panth 87.09),
  vw 118.26 s (kugel 118.49).
* The 19 others keep the final game's values. The menu shows both names; "Look" changes mesh, wheels and paints for all of them in the race. In a replay
  such a driver's paint is 16 or more (the original would take the last paint).
* `--import-demo file folder` does the import without a window, `--demo folder` (before all other options) uses it in checks.

## Race options, best laps, own replays

* The options set the original's word 0x4d3e3c (nitro 0x4000000, trees 2, realistic power 0x80000, opponents wait 0x2000, reverse with the brake 0x10000), gravity
  0x4d3e58, grip 0x4d3e5a and the reversed track 0x4d3e2e. A reversed track is a level of its own: R for the first letter of the name.
* Nitro is the "launch control" key of the controls (bit 8): torque x 3 while held. It heats the engine (car +0x280); above 0.8 the engine takes damage. The bar of
  the nitro field shows the heat. No sound hangs on it in the code read so far; `race_boost` adds one (`Rocket2.wav`, looped, deeper).
* Dials (0x40d5f0..0x40d798, `dials` in `menu.c`), from `Div/Display.TGA`, places from the lower right corner at 640 x 480: ring 85 x 85 of (171, 171) at (-113, -89);
  needle (0x40f8d0, corners 0x46bf88; turn 0 = down, clockwise) at (-70, -46), turn = revs (car +0x224) / +0x23c x 0.7 x 2 pi; a small one (0.4) at (-71, -54) for the
  engine heat: pi + 0.9 x heat - 0.3; gear from row 0, R and N from row 15, speed in three digits.
* Distance: kilometres / length of the track, rounded (0x47eb10), here 1 to 24 laps. The length is the way along the road points, ten units a metre.
* Adapting strength (0x423be6..0x423d12): b = time as the last and more than 200 behind, a = time in front, both as a share of the race.
  b over 30 % with a under 10 %: strength minus (b - 30) / 3; a over 5 %: plus (a - 5) / 3; limits 50 and 100. The engine counts both times itself (car +0x54, +0x58).
* `record.c`: `opennice.rec` beside the program, one line for each track, direction and car: `level;reversed;car;milliseconds;conditions;date`. A lap counts in races
  without weapons and nitro, with the default power, gravity and grip.
* `replays\*.n2r`: header `own_head`, then the arrays of `n2d_replay` as they are (`data.c`), 60 frames a second with weapons, sounds and weather, about 1 MB for a car
  and minute. Files can come from others, so sizes and indices are checked when reading.
* For checks: `--home folder` (best laps and replays of that folder, results as text; laps of the computer driver count), `--set name=number` (as in `opennice.ini`).

## Arcade game

* `arcade.c` follows n2_arc; rules and addresses in docs/menus.md section 2. `opennice.arc` beside the program keeps the running game (written after every race) and the
  ten best; a damaged file is not used. The first ten names and the cars' power come from the player's own `n2_arc.exe` and car files (`race_fame`, `race_power`).
* Direction as in the original (0x40573d): mirrored from the second level on, reversed from the third, both at once in the last.
* Differences: giving up a race counts as
  the last place; starting a race again is not offered. Closing the program during a race: that race is not counted. The demo's two extra cars, once imported, are won together with the next
  stronger car of their class (`arcade_extra`), also in a running game.
* For checks: `--arcade N` plays N whole games by lot without races; `--event 3 --race S` lets the computer drive the next race of the saved (or a new) game.

## Training, time attack, ghosts

* Training is the original's mode 1 (0x4d3e32 = 1: laps without end, no damage), the time attack over a distance an ordinary race with one car. Both always run with
  default power, gravity and grip, so every lap counts for the best laps.
* Set-up (F12, code 0x4246d8..0x4248bb): springs driver +0x58 and gears +0x5a, -2..2, tyres +0x5c, 0 dry, 1 wet; afterwards the car constants are computed again (0x4253c0),
  also while driving. Tyres that do not fit the weather have 0.7 of the grip.
* `ghost.c`: `ghosts\<level> <car> lap.n2r` or `... <laps>.n2r`, an own replay file with one car; the time stands in the driver's name (`1:17.202`). A lap's ghost goes from line
  to line and starts again with every lap; a race's ghost starts with the clock. A better drive replaces the file of its car; a better lap runs from the next lap on.
* The time beside the lap time: frames since the start minus the ghost's frame nearest to the car (searched near the last one). Green = in front of the ghost.
* See-through: the ghost is drawn after the sky, first its depth alone, then its colours mixed 40 : 60 with the picture (`draw_fade`).
* For checks: `--event 1` (training) or `2` (time attack) with `--race`.

## Live race

The race is the C port in `engine/`, unchanged, on memory of its own (`N2_NATIVE` in `n2mem.h`): 2 GB of
reserved addresses in which the original's address a is `n2_base + a`. `engine/world.c` builds track, meshes,
surfaces and cars there from the game files, `engine/session.c` sets the race up and runs one frame.
The constant tables come at run time from the player's own `n2_arc.exe` (1.0.4, German or English *BreakNeck*,
or the German *KingSize* edition with its update 1.0.4a, told by its link time; other builds are refused). The English build is the same program with English texts, so a
few data lie some bytes elsewhere: `moves` in `game/race.c` copies them to the German places (found by
pairing the addresses that the same instruction names in both builds) and puts the strings of three lists into the
page of the resources. A race of the English data comes out the same as of the German ones (`--check-race`, same
cars; the memory differs only by the car list of the install and the texts), and both race together over LAN. KingSize likewise (its data lie 0x50 to 0x70 further on; only its programs were at hand, tried with the files of the
GOG game); the LAN's check sum covers the constants, not the import tables, so a program with the Community Patch counts as the same.

* `race_step` takes the controls and advances 1/60 s. The original steps by the smoothed time between
  two pictures; a fixed step makes the race independent of the frame rate. Pictures in between are blended.
* Each step is written into an ordinary replay in memory (60 per second instead of 15). The drawing knows
  only that replay, so a race can be watched again afterwards and neither side depends on the other.
* Player: last place on the grid; opponents are drawn from the cars of the same class (`#KLAS`).
  Steering by keys moves the wheel gradually (a third of a second to full lock, chosen by hand).
* Fog, evening and morning are only light; the race uses dry (evening: night) conditions for them.
* The chase camera stays on the car's side of rocks and hills; the second view is the original's
  bonnet camera (`#VCAM` values 3 and 4).
* `--race S` draws a picture after S seconds of a race of computer drivers. In `--menu` capital letters
  press and release keys during a race, `.` waits 3 s, `,` 0.3 s.
* What is still missing compared with the original: [features.md](features.md).

Checked with `tools/native_check.py` (same race in Python, whole engine memory compared byte for byte): all 61 levels
with three cars each (every car used) after the set-up and first frame, and 3000 steps with 8 cars on
Arizona 1: no difference. The Python side is checked against the original ([hook.md](hook.md)).

## Log

`opennice.log` beside the program (the one before as `.log.old`): graphics card, settings and seed of every race, every 10 s of driving the place,
speed and frame times, the end of a race, and crashes with their places as offsets into the program (`build\opennice.map`, written by the
linker, names them: offset + 0x140000000). F6, Ctrl+Shift+I or the right stick pressed marks a place (in the menus too, with the menu in the picture) and saves the picture as `mark1.bmp`, `mark2.bmp`, ... (overwritten
at the next start). No names, no folders. Not written for `--shot` and other checks.

## Gamepad vibration

Own addition: the original feeds force feedback wheels (DirectInput, since 1.0.2; 0x438020: blows, full at a change of speed of 30, and
the pull of the front wheels), gamepads have only motors. `feel` in `race.c` reads the player's car after each step and changes nothing:

* blow: how far the change of speed leaves its own running mean; from 0.5 per step on, root of (jolt - 0.5) / 10; a hard one lasts longer (0.08 to 0.33 s).
  Covers walls, cars, landings and explosions;
* rough ground: movement of the four springs per step above 0.25; sliding: slip over what the tyres hold, from 0.95 on (tyre marks begin at 1.1).
  Both stay weak (at most 0.45 and 0.4), so that a blow stands out.

Heavy motor: blows, 0.7 x ground. Fine motor: sliding, ground, 0.6 x blows. Off in menus, pauses, replays and behind other windows.
Measured over 4000 steps of computer drivers (heavy motor, median / 95 % / most): Austria 0 / 0.11 / 0.58, Kanada 0 / 0.11 / 0.18,
Egypt 0.12 / 0.19 / 0.74. Not tried with a real gamepad yet.

## Sound

What is heard when is the original's logic (`engine/sound.c`, the tables by `engine/sound_load.c`; see
[hook.md](hook.md), "Sound logic"). Its calls into the sound library go to a new mixer in `audio.c`.

* Output through WASAPI in the format Windows is set to: stereo, 5.1 or 7.1 (a headset with virtual surround
  reports 7.1). It follows when another device becomes the default, and runs silently without one.
* From the original (0x452f80, 0x454140): full volume up to the sound's range, then 1 / distance; left and right
  in stereo with 15 % always on the far side; the tunnel echo with its three delays; pitch relative to 22050 Hz whatever the file says.
* New: direction over all speakers with equal power, bass channel, 64 voices instead of 16, smooth
  interpolation, files of any rate and 8 bits played right, Doppler effect from the speeds, far sounds and (in stereo)
  sounds from behind a little duller, loud moments rounded off instead of cut, no clicks at the start and end.
* The volume for the surroundings also holds for single calls (birds, bells); the original forgets it there.
* Replays, the game's own and the race just driven: engine speed, throttle and tyre slip are in the recording, crashes
  and horns are its sound events. The engine is set up for the recording's track and cars and only its sound
  logic runs. Outside the car all cars are placed in space, as in the original's replays.
* Music: the WAV files in the game's `Music` folder in random order, during a race. The original plays the CD.
* `--sound channels,seconds,file.wav` with `--shot` writes what would be heard into a file; nothing is played.

Checked: the tables and the logic against Python with `native_check.py --word 838000` (all levels); level per speaker
for a sound all around the listener in stereo, 5.1 and 7.1; tracks of races and a replay looked through for clicks. Judging
the balance by ear is open.

## Displays

Places and sizes are the original's on 640 x 480, scaled with the window's height. All can be switched in the menu
(Settings, Displays) and with the original's keys; F8 switches everything.

* Track map (F2, 0x410000 and 0x40d16f): the road points seen from above, north up, 112 of 128 units long; the start line in red.
  Own car red, others green, cars through or out grey. Drawn once per track at 512 x 512. Also in replays and on the track
  tour; the original shows it in races only.
* Rear-view mirror (F3, 0x4218fb, 0x40edac, 0x40df27): the scene a second time, from 9.25 above and 4 in front of the car's middle
  backwards, 41 degrees wide, sides swapped, without the own car; frame from `Display.TGA`. Not in the outside views.
* Names (F4, 0x4104d0): above every other car up to 700 units away, also through hills as in the original; new: they fade in.
* Curve arrows (F7, 0x421ed0 and 0x40d356): the road point's curve value 1..7 chooses the picture in `pfeile.tga`, negative =
  mirrored. Colour from green over yellow to red: speed minus 1.1 times the lowest speed the next 32 road points allow, from -10 to +10
  m/s. Driving the wrong way shows arrow 4 in red. The original also takes the value -1 of exactly straight points as a speed limit,
  so the arrow turns red near the start line; here those points do not count.

* Own addition to the next point: tyres burst by nails or shots (flags 0x8000 left, 0x10000 right) flash red on their side; they carry no
  damage value, so the original shows nothing.
* Damage (0x40f030, table 0x46be48): the car drawn from 17 parts of `Shadow_.tga` and `Display.TGA`. Each part takes its colour from one
  of the damage values (hook.md "Damage consequences"): 0 engine, 1 tyres, 2 brakes, 4 body, 7 shock absorbers, 8 gearbox. White up to
  50 %, then red more and more up to 90 %, above that flashing once a second. Only in races with damage.
* Weapon (0x40d497): the chosen one as a picture from `tuni.TGA` (4 x 4, 64 x 48 each; items above 14 share pictures 13 and 15), its
  name, orange while at work, its supply as a bar, left of it up to two others at work. The name, count and state come from the item
  slots (hook.md "Items"). Sight (0x40fdf0, 0x40d451): red on the target locked, white in the middle seen from the bonnet.

The computing time of car shadows (searching the ground) is now spent only on cars in view. A frame of a
race with four cars at 2560 x 1440: 2.9 ms with all displays, 2.5 ms before there were any.

## Weapons

The cars carry no visible weapon, in the original neither. A live race writes what the eight item pools hold into every frame of its
recording (`n2d_shot`), so the replay after the race shows it too. The meshes are in `Div\Objects`.

| Pool | Shown as | Original |
|---|---|---|
| 0x4c3998 | `oelfleck` (darkens), `nagfleck` (covers); grow from 0.2 to full size in 0.8 s | 0x411a10 |
| 0x4c47f8 | `shot`, light | 0x411ab0 |
| 0x4c42b0, 0x4c3198, 0x4c50f8 | `rakete1`, `mine1`, `granate1`, solid | 0x411b10, 0x411b70, 0x411bd0 |
| 0x49c788 | explosion: 16 pictures of `xplani1`, 12 per second, half size 50 | 0x411680 |
| 0x49ca90 | `brutz`: a ball of lightning around the car, 2 s | 0x4116e0 |
| 0x49c710 | `bcoll`: two beams growing out of the place, turning against each other | 0x4117f0 |

The original picks the way of mixing by the texture (0x409c00): pictures with alpha cover, flare, lightning and explosion add light. Own
choices: explosion pictures fade into each other and stand a little nearer so that the road does not cut them; the beams add light in
yellow and blue (the original sets such colours, but its untextured faces do not seem to use them). Recordings from files do not show
weapons yet (the shipped ones have none).

## Light and shadows

Own addition; the original only has the blob under the cars. Settings `shadows` (0 as in 1998, 1 normal, 2 fine), `corners`, `glow`;
for pictures `--light N` (shadows + 4 corners + 8 glow). With all of it off the picture is the old one.

* Sun: four shadow maps around the eye, each wider than the one before (half size 140, 480, 1900, 8000 units; 2048 or 4096 texels), moved in
  whole texels, 16 filtered looks. Everything solid throws shadows, keyed textures with their holes, plants turned to the sun.
* The tracks already hold light: the stored vertex light of 0x100 faces is 0.15 (the ambient light) in the shade of the big things
  (measured: lowest value on all six tracks looked at; median 0.16 to 0.23). So a new shadow lowers stored light L to max(0.4 L, 0.4) at most, never below
  what is stored; faces lit by the sun's direction lose the sun and keep some light of the sky.
* Strength by weather (own choice): day and evening 1, morning 0.8, night (moon) 0.6, rain 0.35, snow 0.45, fog 0.2.
* Night: one map for each of the first four headlights, without the lamp's own car.
* Dark corners: 12 looks at the depth picture at half size, smoothed along the depth, before the sky and the effects. Not in the mirror.
* Glow: what is nearly white, halved six times and added again.
* The blob under the car stays, weaker (0.55 instead of 0.8), for the light the car takes from the sky.

Time per frame, four cars at 2560x1440 with all displays: 3.5 ms off, 3.8 normal, 4.8 fine, 5.3 fine at night.

## Bright light and paint

Own additions; settings `hdr` (0, 1) and `paintwork` (0 as in 1998, 1, 2 finer).

* Bright light: the scene is drawn with 16 bit floats a colour, light may go beyond white (sunlit ground up to 1.8, several lamps 1.3, lit faces at night 1.7,
  bright parts of the sky up to 1.5, the sun in the paint far more). At the end up to 0.82 stays as it is, above it a curve nears 1 ever slower, half by brightness, half
  colour by colour. The glow takes what is above 0.9. Light is still added up in the picture's own values as in the original, not in linear ones, or every track would look different.
* Surroundings (`draw_around`): once per picture ground, things, other cars and sky all around the followed car, six faces of 256 (fine: 512) pixels, with smaller copies. All cars use
  this one, so one far away mirrors what the followed car sees.
* Paint: clear coat with 5 % (windows 9 %) head on, more the flatter the look, 60 % at most, added as squares, so that dark paint mirrors more visibly; under it 45 % of the
  colour comes from the blurred surroundings. The sun is a small spot with a soft ring. Where a round edge shows much of the world in a few pixels a smaller copy is taken (it glittered).
* Finer cars (setting `finecars`, `game/refine.c`): corners at one place are joined, edges above 42 degrees and open borders are lines of the body. Every triangle becomes a curved
  patch (PN triangle), cut into 16; along lines the curve follows the line itself, so both sides of an edge get the same points and nothing tears. Long edges stay nearly straight
  (control points move by 0.4 units at most). Wheels: the sides of the polygon are pushed out to the circle. Dents go through the same step. 0.3 ms for eight cars at 3440x1440.
* Windows are the faces marked `chrome`, paint the car's own texture; other smooth faces shine less. With `paintwork` 0 the original's `chrome2` picture is used.
* Cost at 2560x1440 with four cars: 0.4 ms for both together, fine hardly more.
* Mud and rain on the cars (setting `grime`, own, picture only): every cloud of dust in the recording that is not white
  smoke goes to the car nearest to it at that moment (within twice its radius + 30) and adds 0.0002 mud, up to 1; the first
  cloud gives the colour (0.8 times the cloud's), later ones shift it by 3 %. An Arizona race ends at about 0.5 to 0.7.
  Winding back gathers it again from the start. In the shader the mud sits low on the car (car height / radius, more at
  front and back) in spots of a value noise of 1/7 radius, takes the coat away and stops the mirroring where it is thick.
  Rain darkens paint and mud a little and makes the coat 1.8 times brighter. No measurable cost.
* Spray (setting `spray`, own, only in rain): nothing is kept; every picture finds the puffs again from the recorded way.
  Every 0.05 s of the last second each wheel leaves a puff where it touched the road, if the car went faster than 80 units/s
  (fully at 500): it keeps a quarter of the car's speed, goes up 5 and out 2 half car widths a second, grows like the smoke,
  lives 0.5 to 1 s and is faint (rear 0.4, front 0.25). The puffs are sorted with the smoke. A wheel only throws water when
  it touches the ground (contact point less than 0.4 half widths above the highest ground under it, from the faces near the
  car) and no face looking down is within 400 units above it (tunnels, overhanging rocks): cars in the air stay dry. The
  test is kept per car and step. In an Arizona replay car 0 had no contact in about 15 % of the steps: jumps, the tunnel
  and the overhangs. Cost within the measuring noise (6.02 / 6.11 ms).
* Heat shimmer (setting `heat`, own): a pass after the motion blur moves the picture by at most 1.5 pixels with rising
  waves. Over the ground: by the depth from 400 to 2900 units, only where the look runs within about 4 degrees of level,
  by day 1, evening 0.5, morning 0.3, other weather none; Arizona, Australia, Egypt 1, Hawaii, Corsica, Italy 0.6, the
  other tracks 0.3. Behind every car a place of hot air (up to 8, main picture only, not in the mirror), low behind the
  rear, 1.6 half widths big, (0.3 + 0.7 throttle) / (1 + speed / 250); it moves what lies behind it. The main picture's
  depth and eye are kept apart from the mirror's. Cost about 0.04 ms (5.32 / 5.36 ms).
* Film look (setting `film`, own): only for the TV cameras of replays and the car in the menus, after the heat shimmer.
  Sharp at the depth of the followed car; elsewhere a lens blur of 24 looks on a spiral, radius 1.1 % of the picture height
  times |1 - sharp / depth|, at most 1.6 %; a look counts as far as its own blur reaches, so sharp things keep their edges.
  Then a colour by the weather (day a little warm, evening warmer, night and rain cooler) and corners darker by 35 %.
  Cost about 0.16 ms (5.48 / 5.64 ms).
* Relief (setting `relief`, own): textured faces of the world (not cars, not billboards and figures, not at night) take
  the brightness of their picture as height. The slope from four looks one texel (of the mip level in use) apart tilts the
  normal along the picture's own directions (taken from the screen derivatives of place and uv), weaker on smaller mip
  levels; the light changes by 1.5 x (tilted - flat) x sun in the sun only, at least 0.3 of it. A bright spot of mere colour
  reads as a bump. Cost about 0.04 ms (5.77 / 5.81 ms).
* HD textures (setting `hdtextures`, own): if a folder `hd` lies beside the program, a picture is first looked for as
  `hd\<folder of the track or car>\<NAME>.TGA`, then `hd\Div\<NAME>.TGA`, then as in 1998. The pictures are made on the
  player's own computer and never shipped. The HD add-on is a download of its own, so the game stays small: a folder `hdtool`
  beside the program with `realesrgan-ncnn-vulkan.exe` (+ `vcomp140.dll`), the model `4x_HDCube_200k.pth` and
  `realesrgan-x4plus.param` of Real-ESRGAN's models, all unchanged, with their licences. With it there, Settings, Picture
  shows "Make HD textures" (`game/hdmake.c`; without a window: `--hdmake 1`): every `Textures\Textures.SYN` under the game's
  folder, every TGA in it that is not yet in `hd`; each picture wrapped by up to 32 texels of its other side (the pictures
  repeat), one run of the upscaler with a limit of 60 s, in a job object that ends with the program; then cut back, kept
  4 x (2 x, the mean of four, above 256). The model's weights are read out of the zip (the 702 tensors `data/0..701` in
  order, checked against the convolutions of the template) and written once as half floats to `hdtool\models` (the upscaler
  wants "models" in that path); the model file is never unpickled. Byte for byte the same as a Python reference; the pictures
  differ from the reference by 0 to 1.5 steps on average. Enter again stops after the picture in work; what is done stays.
  Tested with all 846 pictures made 4 x (2 x above 256)
  by the model 4x-HDCube (own licence of its author: may be passed on unchanged, no rights on the pictures it makes) with
  Real-ESRGAN ncnn: rock, sand and asphalt gain fine grain, foliage keeps its light; Real-ESRGAN's own model x4plus smoothed
  leaves away and made trees 10 % darker. Holes stay where the colour key of the original is black; nothing else turns
  black. Picture memory per race about 250 MB track + 65 MB Div + 45 MB per car (uncompressed); no cost per frame measured
  (7.61 / 7.64 ms).
  The tracks of N.I.C.E. 1, if its folder is known (`n1_picture` in `game/n1track.c`): their 96 pictures (6 x 7 pages, land,
  sky, the road's second names of the pages) are read as the renderer reads them and written to `hd\N1Egypt\SIGNS.TGA` ...,
  where `texture_as` already looks; a page of the same N1 file once more is copied, not made again. Pages that are mostly
  lettering (`signs`, `werbung*`) are made by Real-ESRGAN's own model `realesr-animevideov3-x4` (two files of the same ZIP
  as the upscaler, unchanged, copied from `hdtool` to `hdtool\models`; without them HDCube): compared on N1's pages with
  HDCube, x4plus, x4plus-anime and 4x-Ground, HDCube frays small letters and digits, animevideov3 keeps them clean and
  sharp (the owner's choice 2026-12-16, sample sheets kept locally); for everything else HDCube stays better. The pages are
  16 bit without alpha; black stays their colour key. 96 pictures, 44 made and 52 copied, 2 min 24 s on a Radeon RX 9070 XT,
  255 MB. The sprite page of the ball bearings is made too, as `hd\N1Egypt\SPRITES.TGA` (97 pictures). The paints and dials of the N1 cars are not yet made (their branch is not merged).
* Eye adaptation (setting `eye`, own): the light of the picture is measured every picture (log mean of 12 x 8 places of the scene, before the
  glow) and the eye follows it, into the dark with 1.5 s, into the light with 0.4 s; a cut starts it again. Where it is darker than the open air
  of the weather (day 0.20, rain 0.13, snow 0.16, fog 0.12, evening 0.15, morning 0.18; measured; not at night, tunnels have lamps there),
  the picture is lit more, up to 3 times; what is bright then goes far beyond white (1.5 times more again) and the glow grows with the square.
  So in tunnels and deep gorges the openings dazzle, and coming out the open air is too bright for a moment. Less than 0.01 ms.
* The glow was never seen up to 2026-12-14: it was bound for reading while it was still the target, which Direct3D drops without a word.

## Air

Own additions, all under the setting `atmosphere` (0, 1).

* Shafts of light (`draw_air`, half size): each look is followed in 24 steps, short ones first, through the sun's shadow maps (2200 units) or at night those of the headlights (900); what
  is lit adds light, much more when looking towards the sun, 40 % of it in front of the sky. A 4 x 4 pattern shifts the steps, the way back to full size averages it out
  along the depth. Strength by weather: day 1, evening 1.3, morning 1.1, fog 0.5, snow 0.25, rain 0.15; cones of the headlights at night 0.3, in a rainy night 0.55. Needs shadows.
* Light in the room (setting `volumetric`: 0 as before, 1 on; own): the sun's part of the shafts is followed in 40 steps instead, each pixel
  shifted on its own, then blurred at half size along x and y (15 looks, not across edges of the depth). Lit air counts as before; lit air with shade
  before and behind it on the way (within four steps) counts 7 times more, fading out far away, and is also seen from the side
  (Henyey-Greenstein, g = 0.45): beams through openings of tunnels, over walls, between trees. Open air stays as it was. Density by weather: fog 3,
  morning 1.7, rain 1.6, snow 1.3, evening 1.2; none at night. Good places: `italien1` road points 522 and 688 by day,
  `austria3` 560 in the evening. The window gallery of `austria1` (595 to 620) faces away from the sun. Cost 0.17 ms at 3440x1440 (2.44 / 2.61 ms).
* Haze: by day and in the evening far things go over into the sky's own colour near the horizon (half of it, half grey blue), e-fold after 13000 units by day, 9000 in the
  evening. The other conditions have the original's fog. Not in the rear-view mirror.
* Flashes: explosions (reach 200), rockets, tracers, lightning, the beam and at night the tail lights shine on everything around and in the air; the eight strongest for the eye.
* Street lamps (Australia 1, setting `streetlamps`, own): in the evening (45 %) and at night the bulb glows and shines on the ground (reach 210) as one of the flashes; the air shows only 7 % of it.
* Smoke and dust are lit as round puffs: sunny and shaded side, light through them against the sun, shadows, at night headlights and flashes (they were nearly black there).
* Cost at 2560x1440: 0.2 to 0.3 ms.

## Nature

Own additions under the setting `nature` (0 as in 1998, 1, 2 grass twice as dense and seen twice as far). Only looks: the race knows nothing of it, and the original pictures stay as they are.

* Fine surface: one picture computed at the start (512 x 512: waves of chance that repeat, with little round grains and holes; slope in red and green, height in blue) is laid over the
  ground by world position in three sizes: grains nearby, spots, and broad ones against the repeating pictures. Road 22 units, soil 46, rock 150 and 38. The slope makes
  lit and shaded sides in the sun. Rock by texture name (`nature_rock`), road as for the wet road; keyed pictures other than rock (signs, rails) stay plain.
* Wind: the plants of the original (objects with `&`) lean more the higher, in gusts that run over the land; palms and bushes most, firs least, cacti and Austria's cows not
  at all. Their shadows move with them. Strength by weather: day 0.7, rain 1.5, snow 1.1, fog 0.3.
* Grass (`nature.c`): tufts on faces whose texture name says grass, verge or leaves, 4.4 to 28 m from the road's middle, about one each 28 square units, less beyond 12 m, only where the
  picture itself is green or yellow. Each takes the picture's colour at its place and the light of its face, so it matches every track. At most 500000 per track (then all of it is thinner),
  always the same ones. Drawn in patches of 400 units up to 800 (1500) units away, smaller towards the end; not in the mirror, not in the paint, no shadows of its own.
* Cost at 2560x1440: 0.1 to 0.3 ms.

## Motion and calm edges

Own additions; settings `motionblur` (0 off, 1 light, 2 strong) and `calmedges` (0, 1). With both off the picture is as before.

* Way of every pixel (`draw_finish`, render size): the world from the depth and the eye's view before; cars and wheels (everything `draw_mesh_draw`
  got with a matrix) draw their own way with the matrix of the picture before (the n-th draw of a mesh is the n-th one before). A cut (more than
  0.25 s, the eye jumps or turns by more than 37 degrees) starts again.
* Calm edges: each picture is shifted by a fraction of a pixel (8 places, Halton 2, 3) and mixed with the ones before, followed along their way
  (Catmull-Rom), kept within what this picture shows around the pixel (colour box of 3 x 3, one standard deviation); the new picture counts
  10 %, more the faster things move (half at 13 pixels). What moves is sharpened again for the eye only (contrast adaptive, never fed back).
  Rain is new in every picture: where its streaks are seen, the pixel takes this picture alone (a mark in the 4th channel of the way, 0.05 ms).
  Keyed pictures keep their leaves far away (alpha raised by a quarter per smaller copy). Thin far things (wires, rails, needles) stop
  breaking into dashes. Measured against 16 samples per pixel the single picture is a little further off than with multisampling alone (softer
  textures in motion); rain streaks get fainter.
* Motion blur after McGuire et al. 2012: longest way per 16 x 16 tile, 12 looks along the longest way around; in front smears over, behind
  shows through. Exposure light a 240th, strong a 90th of a second, at most 1.5 % / 4 % of the picture height. The followed car stays sharp.
* `--lead N` draws N pictures 1/60 s apart before `--shot` (time goes on with `--bench`).
* Cost at 2560x1440 (replay, chase view): calm edges 0.3 ms, motion blur 0.6 ms, both 0.75 ms (6.0 ms without).

## Rain, smoke and the sun

Own additions; settings `wetroad` and `lensflares`.

* Wet road (`draw_wet`): in the rain the ground is drawn a second time as a mirror. Each pixel follows its mirrored ray through the
  depth picture (30 growing steps, 5 halvings) and takes what it meets from smaller copies of the picture: rougher = more blurred. Rays that
  meet nothing take the sky. Only what is on the screen can be mirrored. Strength 0.07 + 0.93 (1 - cos)^3.2, puddles from two noises fixed to the
  ground, rings of drops near the eye, the ground itself darker. Not in the rear-view mirror.
* What shines: textures whose first value in `TXExtra.txt` is above 0 (asphalt 80, concrete 40, stones 60) and paving stones (Egypt lists them with
  0); everything else only gets darker. Checked under the road points of all 12 tracks with that table.
* Roofs (`draw_cast_roof`): a depth picture from straight above, 1400 units wide, 1024 texels. Under tunnels, bridges and stands the road stays dry and no rain
  or snow is seen. The original does this by road points (`#TUNN`), only for the camera as a whole.
* Conditions "rainy night" (`--weather rainynight`): picture of rain and night together; the race uses the original's rain.
* Smoke fades out towards what it touches (within 9 units) instead of being cut by the road.
* Lens reflections (0x411e60, table 0x46c020, ten entries of 20 bytes: place between the sun (0) and the middle of the picture (1), strength, size, part
  of `flare`, colour; parts at 0x46c150). The original counts bright points around the sun in the finished picture; here 36 looks at the depth.
  By day and in the evening. Sizes taken as half sizes in 1/1024 of a 4:3 picture's width (read from the code, no picture to compare with).

Time per frame, four cars at 2560x1440, normal shadows: day 4.5 ms, rain 6.0, rainy night 5.9.

## Rules taken from the original

Addresses: n2_arc German 1.0.4. *Checked* = original code run in `tools/x86emu.py` against the
formula with 3000 random inputs, largest difference 2.6e-6.

* Sun by day: direction to the sun (-0.59761, 0.71714, -0.35857) (0x4990b0 x, b8 y, b4 z),
  strength k = 1.25 (0x4990d0), ambient c = 0.15 (0x485728).
* Light of a face = min(1, a × L + b); texture (or flat colour) × light.

| Faces | L |
|---|---|
| track, 0x100 clear | s × k + c, s = N·sun; from behind -0.3 × s |
| track, 0x100 set | vertex light |
| object, 0x100 set (0x41902d) | clamp(N·sun) × shadow × k + c per vertex |
| object, 0x100 clear (0x4195a3) | s × shadow × k + c, N of the face; from behind -0.1 × s |
| `&` object (0x41b485) | (shadow × k + c) × 0.71 |

* Objects whose OBI name starts with `&` (plants) are billboards (0x41adf0, 0x41b800, at night
  0x41c280): no rotation is passed, the mesh is turned about the vertical axis to face the camera.
* Cars are loaded with `%` before the name: the light offset b is ignored and smooth faces (0x100)
  get the gloss flag 0x80. Gloss (0x419070, *checked*): with r = the eye ray mirrored at N and
  h = max(0, r·sun), L' = min(1, 0.4 L + 0.6 (h² k shadow + c / 2)), plus white (4 (h - 0.75))³ for h > 0.75.
* The texture name `chrome` in a mesh marks window glass: flat colour 0x0987, smooth. In the high
  detail body also gloss, b = 0.3, a = 0.2.
* Paint effects (option 0x800): smooth faces with the car's paint (0x40efd0) and glass are drawn a
  second time with `Div\Textures\chrome2`, added with weight 0.025 + 0.15 × light (0x4198b4). Picture
  coordinates (*checked*): p = -r, m = sqrt(2 + 2 p.y) / 2, u = 0.5 + m p.x, v = 0.5 + m p.z.
* Car shadow: `Div\Textures\shadow_`, shape in the **alpha** channel, the left 800 × 2032 (of 4096) of
  the picture, strength 0.8 (`car_shdw.OIF`).
* The car position (physics, replay) is the ground point: body and wheels are drawn one wheel radius
  higher along the car's up axis. Wheel centres are then at (±track, y6 + travel, axle z) of `#REIF`
  and the tyres touch the road.
* Black texels are transparent only in faces with flag 0x2000 (colour key state, 0x409d4f).
* Sky: `<Track>\Objects\SkyBall.OIF` around the eye, scale 30.
  Its picture reaches only from 6 degrees (Kanada, Italien: 14) below the horizon up to the clouds. The plain faces above and below get their colour at loading (0x4312e0):
  above the picture's pixel (0, 0), below the pixel (0, 119), the lower edge, so that the sea seems to go on; with snow and fog the whole ball is grey.
  Here each corner of the lower faces takes the mean colour of the edge beside it: no visible border.
* Projection: eye 5 units behind the camera position; field of view value 80 = 90° wide at 4:3.
  Wider windows keep the height and show more at the sides.

## Conditions and effects

Read from the disassembly, checked by eye only (no emulator run, no picture of the original to compare with).

| Condition | Sun, light (0x40ee57) | Fog density (0x42ec60) |
|---|---|---|
| day | (-100, 120, -60) normalized, ambient 0.15 | - |
| night | ambient 0.015, sun and vertex light at 10 % (0x417dc0), no gloss, flag 0x800 faces fully lit | - |
| rain / snow / fog | day, no gloss | 0.00015 / 0.0004 / 0.0008 |
| evening / morning | sun (-100, 60, -60), all light × (255, 186, 128) / 255 (0x40a810) | - / 0.0002 |

* Fog: what is left of the picture = (1 - min(1, (distance - 15) × density))³ (0x40b1a9); colour 50 % of the light colour.
* Headlights (0x417dc0): with x, y, z = position in the car's axes, light += max(0, 1 - |x| / (z + 100)) ×
  max(0, 1 - 2 |y| / (z + 100)) × (2 - z / 300) for z up to 600. The original does it per vertex and only for the camera's car.
* Lamps: picture `flare`, (0.5, 0.75)-(0.75, 1), added, fixed size on the screen (half size in 1/1024 of the width).
  Tail (0x4122a0): 32, red, (2 when brake >= 0.2, else 0.8 at night only) × 50 / (z + 50). Head (0x412610): 160 and 64,
  strength ((1 - t)³ × 0.8 + 0.2) × 100 / (z + 100), t = (1 + car direction · view direction) / 2.
* Clouds (`KLOW`, path 0x4413b0, look 0x4115e0): at age a, s = ln(1 + a) / 2, position = p + s × (v + (0, 3a, 0)), strength
  f = life left, size / (0.2 + 0.8 f), colour RGB565; picture `shadow_` (0, 0.5)-(0.18, 0.68).
* Sparks: in the frames of race recordings behind the item pools (sizes in `data.c`), a star and 7 fading ones towards the
  position before (0x4111c0), picture `shadow_` (0.05, 0.75)-(0.19, 0.89).
* Tyre marks (`RUPS`): black with the recorded strength. Rain (0x412f20): streaks of 8 units along the way past the
  camera. Snow (0x413120): flakes of 0.8 from `shadow_`.
* Car state in replays: +12 = angle of the front wheels, +20 = brake.

## Different on purpose

* Light is computed per pixel, reflections stay fixed to the world (the original turns the ray by
  the camera a second time, so they slide when the camera turns).
* Billboards face the eye instead of the picture plane: they do not turn when only the camera turns.
* Spectators (textures `zusch*`) and Corsica's `kuh2d` are flat sheets; with the original's light (smooth normals, sun clamped) those turned away from the sun were black. They have their own kind `DRAW_FIGURE`: stored light or cast shadow, whichever is darker, hardly any direction.
* The shadow follows the ground on a 6 × 10 grid, has the size of the car and fades in jumps.
* Headlights of all cars light the road, per pixel. 2500 rain drops / 4000 flakes instead of 256 (fall speed chosen by
  eye). Tyre marks stay for the whole replay (original: the last 128). The night sky is the day picture at 10 %.
* Mipmaps, 16× anisotropic filtering, 4× multisampling, smooth edges of keyed textures, free render
  scale; a real depth buffer (reversed, 32-bit) instead of sorting.
* Car motion between the 15 recorded frames per second is blended.

## Not there yet

Career, multiplayer and key assignment in the menus. Items, dents, flames, dashboard, the English `n2_arc.exe`.

Checked: all 61 levels load with the same triangle, road point and object counts as `tools/lvl.py`
(13 meshes name a texture `kleinkram`: the original only compares the last 8 letters of a name (0x455c20), so it is `LEINKRAM.TGA`);
all 47 cars drawn. Menus: every screen as a picture, all tracks and cars flicked through, keys, mouse and
settings file in a hidden window; races started, driven by keys, paused, restarted and left there, whole races
of computer drivers to the result. Not tried yet: gamepad, menu sounds, a surround system, full screen, the folder question.

## Where a picture's time goes

Every 10 s of a race `opennice.log` gets a line `drives ...` with the frame rate, the slowest picture and the mean milliseconds per picture of: input (window messages, gamepad), race (the engine's steps), drawing (what the program hands to the card), showing (`Present`, where it waits when the card or the screen is behind), card (the graphics card's own time for a picture, by timestamp queries read four pictures later) and the screen's refresh rate. Card time near the frame time means the card is the limit; a long showing with a short card time means the window waits for the screen or the desktop.

A car's ground shadow takes the ground faces near it from a grid of 256-unit squares that is built once per track (the faces come out in the same order as a walk through all of them, so the shadow is the same). Before, every car walked all faces in every picture: 10 ms per picture on austria4 with its 45 733 faces, which kept a 144 Hz screen at about 60 fps.
