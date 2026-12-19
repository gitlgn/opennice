# opennice

<img src="docs/logo.png" width="192" alt="N2O: the symbol of opennice">

An open reimplementation of the racing game **N.I.C.E. 2** (Synetic 1998,
English title *BreakNeck*), built step by step on top of your own copy of
the original game data.

**Status: version 1.0.0.** `opennice.exe` (Windows, Direct3D 11) has quick races, training, time attack
with ghosts, the arcade game, a career, fox hunting, LAN games and replays, with the original's physics and computer drivers.
Done, begun, open and the differences from the original: **[docs/status.md](docs/status.md)**.

## Download and play

1. **Get the original game.** opennice contains nothing of it. You need *N.I.C.E. 2* 1.0.4, German or English
   (*BreakNeck*), as sold DRM-free by GOG: **[gog.com/en/game/nice_2](https://www.gog.com/en/game/nice_2)**.
   Install it as usual.
2. **Download `opennice-1.0.0.zip`** from the [releases](../../releases), unpack it to a folder you can write to
   (for example `Documents\opennice`, not `C:\Program Files`) and start `opennice.exe`. That is all: a GOG installation
   is found by itself; otherwise the program asks once for the game's folder. No DirectX setup, no runtimes.
   Windows may warn because the program is not signed: "More info" > "Run anyway".

### External files at a glance

None of these files is part of this repository or of the releases. Only the first one is needed. The main menu's page
**"Found content"** shows what opennice has found on your computer and opens the page where you get what is missing.

| What | Needed? | What it brings | Where to get it | How opennice finds it |
|---|---|---|---|---|
| **N.I.C.E. 2** 1.0.4, German or English (*BreakNeck*) | **yes** | the game itself: tracks, cars, sounds, career | [GOG.com](https://www.gog.com/en/game/nice_2) | GOG installation by itself, otherwise asked once |
| **N.I.C.E. 1** (*Have a N.I.C.E. day!*) | optional | 12 tracks, 3 cars, the ball bearings; the German version (*All in One*) also the 13 tracks of the Track Pack | [GOG.com](https://www.gog.com/en/game/have_a_nice_day) | GOG installation by itself, or Settings > "N.I.C.E. 1 folder" |
| **Demo of N.I.C.E. 2**, April 1998 | optional | 2 more cars, original names and paints of 19 others | [Internet Archive](https://archive.org/details/nice-2-demo), free, 24 MB | Settings > "Add demo cars of 1998": choose the ISO or ZIP |
| **Soundtrack of N.I.C.E. 2** | optional | music in the race | [Steam](https://store.steampowered.com/app/1286440/), free, needs the game there | Steam installation by itself, or a folder `Music` in the game's folder |
| **Soundtrack of N.I.C.E. 1** | optional | music in the race | [Steam](https://store.steampowered.com/app/1285980/), free, needs the game there | Steam installation by itself |
| **Your own music** | optional | WAV, MP3, WMA, M4A or FLAC | your own files | Settings > Sound > "Titles and folder" |
| **HD add-on** | optional | sharper textures, made on your computer | `opennice-HD-1.0.0.zip` in the [releases](../../releases) | folder `hdtool` beside `opennice.exe` |
| **Media Feature Pack** | only on Windows N editions | music other than WAV | Windows settings, optional features | by itself |

### German or English version?

GOG gives you the installers of both languages with one purchase. **The German versions contain more:**

| | English | German | Only in the German one |
|---|---|---|---|
| N.I.C.E. 2 | 25 tracks, 43 cars | 31 tracks, 47 cars | the *Tune-Up*: Canada and Italy (three tracks each), four cars |
| N.I.C.E. 1 | 12 tracks | 25 tracks | the *Track Pack*: 13 tracks |

**Easiest: install the German versions and play opennice in English** (Settings > "Language"). The menus are opennice's own,
so only signs, speech and clips stay German. Nothing has to be copied.

**Or add the German content to your English installation.** Install both languages into different folders, then copy on your
own computer (for opennice; whether the original programs like it is not tested, so keep the installers):

* N.I.C.E. 2, from the German to the English folder: the folders `Kanada` and `Italien`, from `Autos` the folders `bave3`,
  `beta`, `tennis` and `tyco`, and the file `Strecken.txt` (the list of tracks, replaces the English one).
* N.I.C.E. 1: every file the English folder does not have yet, above all `IDLS2`, `Lvlmaps2` and `Paletten2`, but also the new
  pictures in `TXPAGES`, `P`, `BACKDROPS` and `M`. Nothing is replaced. In a command window, with your own folders:

  ```
  robocopy "C:\GOG Games\N1 German" "C:\GOG Games\N1 English" /E /XC /XN /XO /XD VIDEOS /XF *.exe goggame* unins*
  ```

Both languages of a game use the same entry in Windows, so opennice finds the one installed **last**. For N.I.C.E. 1 the
folder can be changed in the settings; for N.I.C.E. 2 with the line `game=` in `opennice.ini`. "Found content" shows which
one is in use. Please copy only between your own installations and do not pass the files on. In a LAN game everybody
needs the chosen track and cars; the lobby says who lacks what.

### The optional parts in detail

* **N.I.C.E. 1.** Its tracks and cars are read out of your own installation while you play; nothing is converted or
  copied to disk. Its tracks are in the track list of the quick race and the LAN game, its three cars in every car choice.
* **Cars of the 1998 demo.** The demo of April 1998 has two cars the final game lacks and the original names and paints
  of 19 others. It is kept by the Internet Archive: **[archive.org/details/nice-2-demo](https://archive.org/details/nice-2-demo)**
  ([the ISO](https://archive.org/download/nice-2-demo/NICE2%20Demo.iso), 24 MB). Settings > "Add demo cars of 1998"
  takes the ISO or the item's ZIP as it is; the first start also asks for it.
* **Music.** opennice plays the soundtracks of both games when Steam has them installed; they are free additions to the
  games on Steam, so they need the game there:
  [*Have a N.I.C.E day!* Soundtrack](https://store.steampowered.com/app/1285980/Have_a_NICE_day_Soundtrack/)
  (N.I.C.E. 1, needs [the game](https://store.steampowered.com/app/844940/)) and
  [*N.I.C.E. 2* Soundtrack](https://store.steampowered.com/app/1286440/NICE_2_Soundtrack/)
  (needs [the game](https://store.steampowered.com/app/853330/)). A folder `Music` in the game's folder counts as well,
  and any folder of your own music (Settings > Sound > Titles and folder).
* **HD textures.** `opennice-HD-1.0.0.zip` beside it in the releases is the HD add-on: the upscaler
  [Real-ESRGAN-ncnn-vulkan](https://github.com/xinntao/Real-ESRGAN) and the model [4x-HDCube](https://github.com/Venomalia/HDcube),
  both unchanged and with their own licences. Put its folder `hdtool` beside `opennice.exe` and choose
  Settings > Picture > "Make HD textures": the **first run makes all of about 850 pictures once on your computer**
  (half an hour up to some hours, depending on the graphics card; it needs Vulkan and about 3 GB of space), then switch
  "HD textures" on. With N.I.C.E. 1 there, the pictures of its twelve tracks are made too (about 100;
  signs and adverts by Real-ESRGAN's model animevideov3, which keeps lettering cleaner). Nothing upscaled is ever handed out.

**Windows N editions** (Europe, without Media Player) lack *Media Foundation*. opennice starts anyway, but plays music
only from WAV files then: the Steam soundtracks bring WAV, MP3 of your own need the
*Media Feature Pack* (Settings > Apps > Optional features > Add a feature > "Media Feature Pack").

## What is in here

* `game/`: the program itself ([docs/renderer.md](docs/renderer.md)).
* `engine/`: physics, computer drivers, race rules and items in C.
* `hook/`: `open2h.dll`, loaded into a copy of `n2_arc.exe`; runs unattended test races, logs every physics step and
  can replace original routines with those of `engine/`, or run both and log differences ([docs/hook.md](docs/hook.md)).
* `viewer/` and `tools/`: the earlier browser viewer and the Python tools the knowledge was gained with:

* `tools/synunpack.py`: lists and unpacks Synetic `.SYN` containers
  (including the `!SSM` LZSS compression).
* `tools/oif.py`: parses object and car meshes (`.OIF`).
* `tools/lvl.py`: parses track geometry (`.LVL`), texture lists (`.TXI`)
  and object lists (`.OBI`).
* `tools/track_export.py`: exports a track as a textured OBJ, a top-down PNG
  and a road/object JSON.
* `tools/rpy.py` and `tools/replay_export.py`: parse replays (`.rpy`) and export
  the car paths plus the cars they use (body, wheels, paints).
* `tools/snd.py`: parses track ambience sounds (`.SND`).
* `tools/car.py`: parses the car physics files (`Autos\<car>\<car>.txt`).
* `viewer/`: a small three.js viewer for exported tracks (terrain + placed objects), with a fly-along-road
  camera and replay playback (chase cam, the game's TV camera shots, skid marks, seek bar) (`tools/serve.py` serves it locally).

* `tools/physics.py`: the car physics step (0x431a80) reimplemented: drag, engine,
  clutch, automatic gearbox, drive force, grip, contacts with road, objects and
  other cars, suspension, damage, skid marks, dust, stuck reset, track items.
  Bit-identical to the original on recorded races and on fuzzed inputs, checked
  against the original code run in an emulator (`tools/x86emu.py`,
  `tools/physics_check.py`, `tools/step_check.py`).
* `tools/world.py` + `tools/sim.py`: the physics step standalone, without the game
  or the emulator. `world.py` builds the engine memory the step reads from the game
  files (track tables, per-lane face lists, surface table, textures, object and car
  meshes, car types), `cars.py` builds a car's start record (car set-up and start
  grid, byte-equal to the original routine run in the emulator), `sim.py` runs it
  frame by frame. A recorded 1500-step race replays bit-identically from its start
  state ([docs/hook.md](docs/hook.md#standalone)).
* `tools/race.py`: the race logic and driver AI between two physics steps (road
  progress, laps, ranking, pit stops, speed plan, traffic, overtaking, steering,
  pedals), the start countdown and the session start (grid, clocks). `sim.py drive`
  runs a recorded race in a closed loop, `sim.py from-start` from before the start with
  everything built from the files: 1500/1500 steps bit-identical to the original.
  `race.race_setup` ports the menu's race set-up (0x423080), so `sim.py start` runs a
  whole AI race (one or more cars) from the game files alone, to the finish. A 4-car
  recording replays bit-identically for all cars (2999/2999 frames), and a whole recorded
  4-car race (21,082 steps, to the finish) replays from the files plus the game's clock.

Format notes: [docs/formats.md](docs/formats.md).

## No game data here

This repository contains only our own code and format documentation. You need
a legal copy of N.I.C.E. 2 (for example from GOG). Never commit extracted
assets or decompiled code.

## Build it yourself

With Visual Studio 2022 and the Windows SDK:

```
game\build.cmd
game\build\opennice.exe
```

The program only reads the game's folder; settings and saved games lie beside the program. `tools\release.ps1` builds both
release ZIPs into `local\release`.

## Cheats

The original's five cheat words work here, too. Type a word with the letter keys, in the menu or during a race, in one
go: no Shift, no other key in between, otherwise start again. A note at the top right says what happened. Nothing is
saved: after a restart all cheats are off. Typing a word a second time switches its cheat off.

| Word | What it does |
|---|---|
| `IMPACT` | Endless ammunition for every car that has weapons. Works at once. |
| `MACHTHREE` | From the next race on you drive the **Funny Car** (4100 hp, the car of the folder `Autos\cheat`), whatever car you chose. |
| `OVERKILL` | In the next race you alone get all weapons, also in a race without weapons. Once only. |
| `BUGGYBOY` | Developer keys in the race: **W** repairs your car, **A** lets the computer drive (press again to drive yourself), **9** / **6** make the opponents 1 % stronger / weaker. |
| `ALLOFF` | Switches all cheats off. |

Cheats only count in races on one computer; in a LAN game they do nothing. A race with a cheat sets no best lap and
leaves no ghost. The Funny Car can also be chosen in the car list, but it never drives as an opponent; in a LAN game
only when the host allows it ("Funny Car allowed"). Details: [docs/features.md](docs/features.md#cheats).

### Career cheats

The career of the original has seven more words. Each works only on its own screen of the career; type it there the same way.
What they change in the career is saved with it.

| Word | Where | What it does |
|---|---|---|
| `HILDEGARD` | Car dealer | You get 250,000 $. Works every time. |
| `CARINFO` | Car dealer | Shows the numbers of the car on offer: new price, sale price, repairs, kilometres, levels of the parts, nitro. Type it again to hide them. |
| `LISELOTTE` | Workshop | Your car of this class gets every part at level 5 and nitro, free. |
| `LISELOTTE` | Weapons | Every weapon you own is loaded with 99 shots. |
| `LIKEPAMELA` | Career menu | The same as `LISELOTTE` in the workshop. |
| `ARMANDA` | Standings | Each of the three classes goes one league up (at most Master). |
| `CLEMENTINE` | New career | Adds the row "League": all three classes start in the league you choose. |
| `MCCOY` | Race options | Shows the opponents' strength of each career class. Type it again to hide it. |

## Python tools and viewer

```
python -m venv .venv
.venv\Scripts\pip install numpy pillow
.venv\Scripts\python tools\synunpack.py tree "<game folder>" <unpacked>
.venv\Scripts\python tools\track_export.py <unpacked> Austria austria1 <export>\austria1
.venv\Scripts\python tools\replay_export.py <unpacked> <export> <unpacked>\FahrKauf\CarRepla\mark5.rpy
.venv\Scripts\python tools\serve.py <export>
```

Then open http://127.0.0.1:5190/.

## License

opennice is free software under the GNU General Public License v3.0 or later
(see [LICENSE](LICENSE)). This covers the code and documentation in this
repository only; N.I.C.E. 2 and its data remain the property of their owners.
