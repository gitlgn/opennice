# opennice

<img src="docs/logo.png" width="192" alt="N2O: the symbol of opennice">

An open reimplementation of the racing game **N.I.C.E. 2** (Synetic 1998,
English title *BreakNeck*), built step by step on top of your own copy of
the original game data.

**Status: version 1.0.3** for Windows 10 and 11. What is done and open, and the differences from the original:
**[docs/status.md](docs/status.md)**.

## Pictures

**Then and now:** the original programs in their own 640 x 480, and opennice with everything switched on

| The originals | opennice |
|---|---|
| ![N.I.C.E. 1, original program](docs/pictures/compare-nice1.jpg) | ![The same track and car in opennice](docs/pictures/compare-opennice1.jpg) |
| *N.I.C.E. 1: Swiss 2, in the Impala* | *The same village, the same car and weather, seen from outside* |
| ![N.I.C.E. 2, original program](docs/pictures/compare-nice2.jpg) | ![The same bend and car in opennice](docs/pictures/compare-opennice2.jpg) |
| *N.I.C.E. 2: Austria 1 in the rain* | *The same bend, car and weather* |

**Off and on:** the same moment of the same replay, with the modern graphics off and on. Every effect has its own switch in the settings.

| Off | On |
|---|---|
| ![Rain, modern graphics off](docs/pictures/rain-before.jpg) | ![Rain, modern graphics on](docs/pictures/rain-after.jpg) |
| | *The wet road mirrors, spray behind the cars, relief on the walls, HD textures* |
| ![Village, modern graphics off](docs/pictures/village-before.jpg) | ![Village, modern graphics on](docs/pictures/village-after.jpg) |
| | *Shadows of the houses, light beyond white, relief of stone and cobbles, HD textures* |

| Morning | Rainy night | Evening |
|---|---|---|
| ![Canada on a misty morning](docs/pictures/canada-morning.jpg) | ![Rainy night](docs/pictures/rainy-night.jpg) | ![Italy in the evening](docs/pictures/italy-evening.jpg) |
| *Sunbeams, haze* | *Headlights, wet road, grass* | *Low sun, long shadows, relief* |

**Special tracks**

| Alpine Grand Prix IV, hidden and unfinished in the original | Moscow, Track Pack of N.I.C.E. 1 | Sci-Fi, Track Pack of N.I.C.E. 1 |
|---|---|---|
| ![Alpine Grand Prix IV](docs/pictures/hidden-alpine.jpg) | ![Moscow](docs/pictures/n1-moscow.jpg) | ![Sci-Fi](docs/pictures/n1-scifi.jpg) |

**Special cars:** one that N.I.C.E. 2 hides behind a cheat, two that only its demo had, three of N.I.C.E. 1

| Hidden: the Funny Car, 4100 hp | Demo of 1998: the beetle | Demo of 1998: the pick-up |
|---|---|---|
| ![The Funny Car](docs/pictures/funny-car.jpg) | ![The beetle](docs/pictures/demo-beetle.jpg) | ![The pick-up](docs/pictures/demo-pickup.jpg) |

| N.I.C.E. 1: Impala | N.I.C.E. 1: Mustang (right) | N.I.C.E. 1: Hellcat (right) |
|---|---|---|
| ![The Impala](docs/pictures/n1-impala.jpg) | ![The Mustang](docs/pictures/n1-mustang.jpg) | ![The Hellcat](docs/pictures/n1-hellcat.jpg) |

Content of N.I.C.E. 1 and of the demo needs your own copy of them ([External files](#external-files)). Taken in opennice with the
HD add-on, except the two pictures of the originals. The game content shown belongs to its owners and is not part of this project.

## What it offers

* **Modes:** quick race, training, time attack with ghosts, arcade game, career, fox hunting, death match, race series, replays
* **LAN games** on up to eight computers, with the track and cars shown in the lobby; all need the same version of opennice
* **Modern picture** in any resolution up to ultrawide, every effect a switch; rounder cars computed from the original models; optional HD textures made on your computer
* **Opponents that wait**, as in the original: if you are last and more than 600 m behind, they slow down. A switch in the race options
* **More weather:** fog, morning, evening and rainy night beside day, night, rain and snow; every track also mirrored
* **N.I.C.E. 1 built in**, if you own it: up to 25 tracks, three cars, its films and title pictures
* **Two cars of the 1998 demo** that the finished game lacks, if you add the free demo
* **Faults of the originals fixed:** see [below](#fixed-faults)
* **All 12 cheats** found in the original, five for races and seven for the career: [list and explanation](docs/cheats.md)
* **Keyboard and gamepad**, freely assignable: see [Controls](#controls)
* German and English

## Fixed faults

The most important ones; [the full list](docs/fixes.md) also has those of opennice's own development.

* **Ground and walls that vanish** at high detail in N.I.C.E. 2
* **Other cars that appear too late**, also in the mirror
* **Stretched picture and tiny displays** on modern screens
* **Black spectators**, lit from one side only
* **Mirrored tracks** with sounds and sky in the wrong places
* **Possible crashes** by a division by zero in the race
* **Music only from the CD** and settings that need administrator rights
* **Houses hanging in the air** on the Track Pack's tracks of N.I.C.E. 1
* **An unfinished fourth track of Austria** in the game's files, now complete
* **Two faults of the career** are kept on purpose (repairs you can afford are free; one trip costs nothing); a switch corrects the repairs

## Download and play

1. **Get the original game.** opennice contains nothing of it. You need *N.I.C.E. 2* 1.0.4, German or English (the German *KingSize* edition, too, with its update 1.0.4a)
   (*BreakNeck*), as sold DRM-free by GOG: **[gog.com/en/game/nice_2](https://www.gog.com/en/game/nice_2)**.
   Install it as usual. Do you own it on [Steam](https://store.steampowered.com/app/853330/)? That version works too, no need
   to buy it again: see [GOG or Steam?](#gog-or-steam)
2. **Download `opennice-1.0.3.zip`** from the [releases](../../releases), unpack it to a folder you can write to
   (for example `Documents\opennice`, not `C:\Program Files`) and start `opennice.exe`. That is all: a GOG or Steam installation
   is found by itself; otherwise the program asks once for the game's folder. No DirectX setup, no runtimes.
   Windows may warn because the program is not signed: "More info" > "Run anyway".

## Controls

Keyboard and gamepad work at the same time; there is nothing to switch. All 14 actions can be assigned in Settings >
"Controls", up to two keys or inputs each.

| Device | Supported? |
|---|---|
| **Keyboard** | yes |
| **Xbox controllers** (360, One, Series) and others that work as an Xbox controller (XInput) | yes, with analogue steering, throttle and brake, and vibration (strength adjustable); also in the menus. Up to four may be connected: the one used last drives, or choose one by its name in Settings > "Controls"; all of them work in the menus |
| **PlayStation, Switch and older controllers** | not directly; only through a program that presents them as an Xbox controller, such as Steam Input or DS4Windows (not tested) |
| **Steering wheels, pedals, joysticks** | not directly, and no force feedback |
| **Mouse** | menus only |

| Action | Keyboard | Xbox controller |
|---|---|---|
| Steer | Left / Right or A / D | left stick |
| Throttle, brake and reverse | Up / Down or W / S | RT / LT |
| Handbrake | Space | A |
| Gear up / down | E / Q | X / B |
| Nitro | N or Shift | D-pad down |
| Fire, next / previous weapon | Ctrl or F, X / C | RB, D-pad right / left |
| Back onto the road | R | Back |
| Horn | H | LB |
| Camera | F1 or V | Y |
| Pause | Esc | Start |

## External files

None of these files is part of this repository or of the releases. Only the first one is needed. The main menu's page
**"Found content"** shows what opennice has found on your computer and opens the page where you get what is missing.

| What | Needed? | What it brings | Where to get it | How opennice finds it |
|---|---|---|---|---|
| **N.I.C.E. 2** 1.0.4, German or English (*BreakNeck*) | **yes** | the game itself: tracks, cars, sounds, career | [GOG.com](https://www.gog.com/en/game/nice_2) or [Steam](https://store.steampowered.com/app/853330/) | GOG or Steam installation by itself, otherwise asked once |
| **N.I.C.E. 1** (*Have a N.I.C.E. day!*) | optional | 12 tracks, 3 cars, the ball bearings; the German version (*All in One*) also the 13 tracks of the Track Pack | [GOG.com](https://www.gog.com/en/game/have_a_nice_day) or [Steam](https://store.steampowered.com/app/844940/) | GOG or Steam installation by itself, or Settings > "N.I.C.E. 1 folder" |
| **Demo of N.I.C.E. 2**, April 1998 | optional | 2 more cars, original names and paints of 19 others | [Internet Archive](https://archive.org/details/nice-2-demo), free, 24 MB | Settings > "Add demo cars of 1998": choose the ISO or ZIP |
| **Soundtrack of N.I.C.E. 2** | optional | music in the race | [Steam](https://store.steampowered.com/app/1286440/), free, needs the game there | Steam installation by itself, or a folder `Music` in the game's folder |
| **Soundtrack of N.I.C.E. 1** | optional | music in the race | [Steam](https://store.steampowered.com/app/1285980/), free, needs the game there | Steam installation by itself |
| **Your own music** | optional | WAV, MP3, WMA, M4A or FLAC | your own files | Settings > Sound > "Titles and folder" |
| **HD add-on** | optional | sharper textures, made on your computer | `opennice-HD-1.0.3.zip` in the [releases](../../releases) | folder `hdtool` beside `opennice.exe` |
| **Media Feature Pack** | only on Windows N editions | music other than WAV | Windows settings, optional features | by itself |

## GOG or Steam?

Both work, for N.I.C.E. 2 and for N.I.C.E. 1. opennice finds either by itself, in any Steam library folder; if both are
installed, it takes GOG's.

* A player compared them: the Steam versions are 1.0.4 as well and have the same content as the German GOG versions, including the
  *Tune-Up*. (The author has only GOG's and tested the search with a copy laid out like Steam's.)
* The soundtracks are only on Steam: free, but they need the game there.
* **To use another folder** than the one found: for N.I.C.E. 2 the line `game=` in `opennice.ini`, for N.I.C.E. 1
  Settings > "N.I.C.E. 1 folder". "Found content" shows which one is in use.

## German or English version?

This is about GOG, which gives you the installers of both languages with one purchase. **The German versions contain more:**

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

## The optional parts in detail

* **N.I.C.E. 1.** Its tracks and cars are read out of your own installation while you play; nothing is converted or
  copied to disk. Its tracks are in the track list of the quick race and the LAN game, its three cars in every car choice.
  Its films and shop animations are in Settings > "Eddi and the clips"; its title pictures come before a race (can be switched off).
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
* **HD textures.** `opennice-HD-1.0.3.zip` beside it in the releases is the HD add-on: the upscaler
  [Real-ESRGAN-ncnn-vulkan](https://github.com/xinntao/Real-ESRGAN) and the model [4x-HDCube](https://github.com/Venomalia/HDcube),
  both unchanged and with their own licences. Put its folder `hdtool` beside `opennice.exe` and choose
  Settings > Picture > "Make HD textures": the **first run makes all of about 850 pictures once on your computer**
  (half an hour up to some hours, depending on the graphics card; it needs Vulkan and about 3 GB of space), then switch
  "HD textures" on. With N.I.C.E. 1 there, the pictures of its twelve tracks are made too (about 100;
  signs and adverts by Real-ESRGAN's model animevideov3, which keeps lettering cleaner). Nothing upscaled is ever handed out.

**Windows N editions** (Europe, without Media Player) lack *Media Foundation*. opennice starts anyway, but plays music
only from WAV files then: the Steam soundtracks bring WAV, MP3 of your own need the
*Media Feature Pack* (Settings > Apps > Optional features > Add a feature > "Media Feature Pack").

## Report a problem

[Open a report](https://github.com/gitlgn/opennice/issues/new/choose), in English or German; a free GitHub account is needed.
Attach `opennice.log`, which lies beside the program. Reports about gamepads, LAN games and different graphics cards help most.

## For developers

The program is in `game/`, the original's physics, computer drivers and race rules in `engine/`, both plain C. The rest are the
tools and documents the knowledge was gained with: [docs/development.md](docs/development.md).

## No game data here

This repository contains only our own code and format documentation. You need
a legal copy of N.I.C.E. 2 (for example from GOG or Steam). Never commit extracted
assets or decompiled code.

## Build it yourself

With Visual Studio 2022 and the Windows SDK:

```
game\build.cmd
game\build\opennice.exe
```

The program only reads the game's folder; settings and saved games lie beside the program. `tools\release.ps1` builds both
release ZIPs into `local\release`.

## License

opennice is free software under the GNU General Public License v3.0 or later
(see [LICENSE](LICENSE)). This covers the code and documentation in this
repository only; N.I.C.E. 2 and its data remain the property of their owners.
