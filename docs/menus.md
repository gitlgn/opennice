# Front end (menus) of n2_arc and n2_std

Basis for a new front end that keeps the original look. Addresses are for the German GOG build
1.0.4 (`n2_arc.exe` unless marked *std*). **[v]** = verified in code or files, **[i]** = inferred
(not traced to the end). UI labels are given in English with the German original where it helps to
find the entry. The options block, driver records and race set-up are described in
[hook.md](hook.md) and in the ports (`tools/race.py` `race_setup`, `tools/cars.py`).

## 1. n2_arc: screens and flow

Main (0x449da0) reads the registry (0x44a620), then calls the front end 0x401000 unless the
record-lap or benchmark mode is set (0x44a03c..0x44a05c) **[v]**. 0x401000 initialises the menu
engine (0x44cdb0), counts the cars per class (0x408800 x 12 into 0x472698), builds the car list
(0x406e70) and runs the main menu 0x401050. Leaving the main menu ends the game; the registry is
written on exit (0x44a7f0) **[v]**.

| Screen (function) | Background | Entries / content |
|---|---|---|
| Main menu 0x401050 | `Backs\Start` | Single races, New arcade game, Continue arcade game (greyed when `AutoSave.d8a` is missing, 0x401189), Time attack best race, Time attack best lap, Multiplayer (only if DirectPlay providers exist, 0x40140f), Options, Controls, Replays, Hall of Fame; Cancel = quit **[v]** (jump table 0x401460) |
| Track choice 0x402a00 | `Backs\Strecken\<scenario>` | scenario list, track list, variant, Ok / Cancel; writes track folder 0x4d3e14 and level 0x4d3e20 **[v]** |
| Car choice ("Viewer") 0x4060a0 | `Backs\Viewer` | classes, sponsors, types, rotating car, Race / Ok / Cancel **[v]** labels, rotation **[i]** (fmod 0x45c3c0 per frame) |
| Race start 0x405d70 | loading screen 0x409750 | grid / driver set-up, items for the player (0x44a1d0), mode 0x4d3e32, player slot 0x4d3e40, time limit 0x4d3e38, record threshold 0x4d3e48, then the race via `[0x4d4044]` (0x423070) **[v]** |
| Race results 0x408840 | `Backs\Rergeb` | position, times, gap (`-%i laps`), "Wrecked!", "Aborted!", best lap holder **[v]** |
| Arcade game 0x4050d0 | `Backs\arcade` | info (races left, level, races to next level, hiscore), your car, misc (Options, Controls, Placement, Hall of Fame, Replays), track mode, race type (type race / class race), Race / Cancel **[v]** |
| Arcade sign-up 0x407710 | `Backs\AnMeld` | player name, races per level, race type **[v]** |
| New car / new level 0x406b70 / 0x406d10 | `Backs\NeuAuto`, `Backs\NeuLevel` | "%i new cars!", "promoted to %s" (Rookie, Amateur, Pro, Master) **[v]** |
| Placement 0x408d20 | `Backs\Ranking` | points table of the arcade game **[v]** |
| Game over / finished 0x409490 / 0x4095f0 | `Backs\gover`, `Backs\fertig` | plays `Arcade\Replays\gover.rpy` / `fertig.rpy` behind the screen (0x43cd20) **[v]** |
| Hall of Fame 0x409180 | `Backs\Ranking` | 10 best arcade scores, new entry inserted by 0x4090e0 **[v]** |
| Time attack 0x403ea0 | `Backs\Ghost` | player, car, sponsor, laps, time, player name, ghost list with up/down arrows (`Pf_ho`, `Pf_ru`); track and car choice as above; "New ghost file saved!" note 0x409360 (`Backs\dummy`) **[v]** |
| Options 0x403020 | `Backs\Optionen` | 24 on/off switches + 3 numbers, table-driven (section 2) **[v]** |
| Controls 0x403560 | `Backs\Steuer` | device (keyboard/gamepad, joystick, wheel), 14 bindings shown as `Key:` / `Joy:` (0x4033d0) **[v]** |
| Replays 0x407f20 | `Backs\Replay` | list of `Replays\*.RPY`, info (player, length, best lap, position, cars, track, weather, cut), Play, Rename, Delete **[v]** |
| Multiplayer 0x401500 / lobby 0x401b20 | `Backs\Netzwerk`, `Backs\Netwait` | connection (IPX, TCP/IP, modem, null modem), host or join, my name, search session, sessions, wait for host / drivers, number of races, then track and car choice and the race; DirectPlay session name `NICEARC2` **[v]** strings, flow **[i]** |

```
Main ─┬─ Single races ─> Track ─> Car ─> Race start ─> race ─> Results ─> Main
      ├─ New arcade ─> Sign-up ─> Arcade game ─┬─ Race ─> Track/Car (random plan) ─> race ─> Results
      │                                        │          ─> [New car] [New level] ─> Placement ─> Arcade game
      ├─ Continue arcade ─> Arcade game        ├─ Options / Controls / Placement / Hall of Fame / Replays
      │                                        └─ last race ─> Finished | Game over ─> Hall of Fame
      ├─ Time attack race|lap ─> Ghost screen ─> Track ─> Car ─> race ─> (ghost saved note)
      ├─ Multiplayer ─> Lobby ─> Track ─> Car ─> race ─> Results ─> Lobby
      ├─ Options    ├─ Controls    ├─ Replays ─> playback    ├─ Hall of Fame
      └─ Cancel ─> quit
```
Nesting is at most 3 screens deep; every sub-screen returns to its caller with Ok or Cancel **[v]**.
There is no in-game graphics or sound screen in n2_arc: resolution, renderer and sound device come
from the external `N2_Setup.exe` (registry `Setup`), volumes and view distance are registry-only **[i]**
(the value names exist, 0x46f344.., but no menu label references them).

## 2. Values, storage and what they feed

**Options block 0x4d3e14..0x4d3e60** (layout in `race.py` `G_OPTS`): track folder +0, level +0xc,
mirror +0x18 (0x4d3e2c), reversed +0x1a, race conditions +0x1c (0x4d3e30; 0 day, 1 night, 2 rain,
3 snow, 4 fog, 5 evening, 6 morning), mode +0x1e,
laps +0x20, time limit f32 +0x24, options word +0x28 (0x4d3e3c), player slot +0x2c, record
threshold +0x34, opponent strength % +0x3c (0x4d3e50), start view mode +0x3e, gravity +0x44
(0x4d3e58), grip/roll +0x46 (0x4d3e5a). Consumed by `race_setup` 0x423080 (ported).

Two names that were disputed, settled in code **[v]**:
* +0x1c is the **race conditions**, not a gearbox switch: the level loader 0x42ec60 selects with it
  (jump table 0x430ca0), and `race_setup` sets every driver's i16 +0x5c (wet tyres) to 1 for rain and
  snow (0x42309f..0x4230b7). The gearbox is bit 0x100 of the options word. (`tools/physics.py` still
  calls the driver word `drv_auto`.)
* +0x3c is the **opponent strength**, not the grip: it goes to 0x46d254 and, as a factor, to 0x4af528,
  which only the AI reads (0x42b7c4, 0x42ba41, 0x42bd99); modes other than 0 use 100.

**Options screen table** 0x46b228: 27 records of 16 bytes {kind (0 bit, 1 number), mask or min,
max, current value}, labels from text ids 27..53 (list 0x46b1b8). Bits are read and written with
0x448070 (1 set, 2 clear, 3 toggle) on the options word **[v]**:

| Label | Bit | Ported use | Label | Bit | Ported use |
|---|---|---|---|---|---|
| Replay recording | 0x1 | recorder | Paint effects (Lackeffekte) | 0x800 | |
| Replay dust | 0x100000 | | Wait logic (WarteLogik) | 0x2000 | |
| Replay skid marks | 0x200000 | | Track sounds | 0x8000 | `sound_load` OPT_AMBIENT |
| Tree collision | 0x2 | | CD audio | 0x4000 | music |
| Names | 0x4 | | Brake = reverse (TastRW) | 0x10000 | `controls` OPT_REVERSE |
| Track map | 0x8 | | Damage | 0x20000 | |
| Rear mirror | 0x10 | `camera` OPT_MIRROR | Transparent ghost | 0x40000 | |
| High detail | 0x20 | `cars` OPT_HIGH_DETAIL | Realistic acceleration | 0x80000 | `cars` OPT_REFU_ALT |
| Arrows | 0x80 | | Radio fx (Funk-Fx) | 0x400000 | `sound` OPT_SOUND_FX |
| Automatic gearbox | 0x100 | | Deformation | 0x800000 | items_pool8 visual damage |
| HUD (Anzeigen) | 0x200 | | Warm-up | 0x1000000 | `race_setup` single-driver path |
| MPH | 0x400 | | Nitro booster | 0x4000000 | |

Numbers: laps 3..24 (0x4d3e34), opponent strength 20..100 (0x4d3e50), gravity 100..300 (0x4d3e58),
entered as up to 3 digits (0x44d8a0) and clamped **[v]**. Bits not on the screen: 0x40 (items),
0x1000, 0x2000000 (`camera` OPT_NO_FREELOOK), others; grip/roll 0x4d3e5a has no menu entry **[v]**.

**Registry** (code opens `HKLM\Software\SYNETIC\HAND\V2` with RegCreateKeyEx, 0x44a64f; on the
GOG install the values are found under HKCU, redirected by the compatibility layer **[i]**):
`BetaOptions` (options word, default 0x83ab98), `BetaRunden` (laps, 5), `BetaGegPerf` (0x4d3e50),
`BetaGrav` (180), `BetaGrip` (0x4d3e5a, 100) read 0x44a620, written 0x44a7f0 and after the options
screen (0x4033bb) **[v]**. Also `Source`/`Destination` (CD and install folders), `SichtWeite`,
`MotVol`/`GegVol`/`SfxVol`; `Setup\ConfigSelected` names a subkey with `Xres`, `Yres`, `Depth`,
`Device`, `Filter`, `Flags`, `Primary`; `Setup\Sound`, `ForceFeedBack`; `Input\<device name>`
(REG_BINARY, 40 bytes: 1 byte + 13 x 3-byte bindings with DirectInput key codes, 0xff = unbound)
and `Input\Device` **[i]** layout from a stored value.

**Files** (all little endian; game folder):
* `Arcade\AutoSave.d8a` (read 0x404ec0, written 0x404fd0 after each arcade step); loading it
  replaces the driver records the race uses **[v]**:

  | Part | Content |
  |---|---|
  | header i16 +0 | races per level (0x4726e0; 3..24, default 6, set at sign-up) |
  | +2 / +4 | plan length (0x4728e8) / index of the next race (0x4726c8) |
  | +6 | race type chosen at sign-up (0x479cd0; type race / class race) |
  | +8 | number of unlockable cars (0x4726d0) |
  | +0xa | level (0x47bd60; race index / races per level, 0 Rookie .. 3 Master) |
  | +0xc | races finished as 1st to 3rd so far (0x4726dc); unlocks the cars |
  | +0xe | score (0x47bd58, stored as 16 bit) |
  | 0xba0 bytes | 8 driver records of 0x174 (0x4c5b2c); +0x92 finishing position, +0x170 points of the level, +0x172 placement |
  | plan length x 80 | race plan (0x477ed0); +0x48 done flag, +0x4c race conditions |
  | count x 20 | unlock records (0x472998): +0xc car, +0xe such races needed, +0x10 unlocked |
  | 12 dwords | cars per class (0x472698) |

  After a race (0x405bf2..0x405d10) the points for the position (table 0x46b11c) are added to every
  driver and to the score. When a level is complete, a placement of 4th or worse ends the game
  (0x405c77: the value counts from 1 and must be below 4), otherwise points and placements are reset and the next level starts; finishing the last
  race of the plan ends the game as won. A finish among the first three (0x405cbb) can unlock
  new cars. Points for places 1..6: 10, 6, 4, 3, 2, 1 (the table's entry 0 is the last Hall of Fame score). Equal points: the player first (0x408de5).

  Further rules **[v]**, all ported in game/arcade.c:
  * Race plan 0x407310: 4 x races per level; scenario, then track, among the least used ones by lot (0x4076a0). Conditions by lot from 14 entries (0x46b448: 8 x day, then
    morning, night, rain, fog, evening, snow), each again when all have been used; no snow on Austral, Egypt, Hawaii, Arizona, AustKang (0x407240).
  * The player chooses among the next three open races (0x4051a6). Track mode: as many of normal, mirrored, reversed, both as the level allows (0x40573d).
  * Opponents' strength at least 40, 60, 80, 90 % by level, at most 100 (0x4051f0); the start grid is the finishing order of the race before, in the first race 1 to 8.
  * Opponents 0x405d70: type race = the player's car; class race = by lot among the won cars of the player's class, two places up and down in the order of winning, evenly.
    Weapons only when the player's car is of class 9 (0x405d92).
  * Cars 0x406e70: in each class the weakest first (best torque x speed of the curve, +0x124, over +0x134 + 0.5, over +0x138); the classes take turns, the one with most cars
    first. Car i of n needs x^2 * plan / (2 - x^2) good races, x = i / n.
  * Only a finished game enters the Hall of Fame (0x405d34), not a game over.
* `Arcade\HiScore.d8a` (0x408fd0 / 0x409070): 10 x {char[20] name, i32 score} + u32 checksum
  (per dword: `acc = rol(acc ^ 0x734c315d, 7) + dword`, 0x408f90); bad checksum = built-in table **[v]**.
* Ghosts: `Ghosts\<track>\<name>#<n>Lap.rpy`, `...#<laps>#<n>Race.rpy` (0x46d834); replays
  `Replays\<name>.rpy` (format in formats.md); `rekord.txt` only in record-lap mode.

## 3. Menu engine (n2_arc)

* **Screens are code**, one function per screen; no screen table. A screen clears the widget pool
  (0x44ceb0), adds widgets, then loops: `0x44db80` (input, hover, tweens) / `0x44de80` (draw) /
  `0x44e040` (present) / `0x4493a0` (message pump) until a selectable widget is clicked **[v]**.
* **Widget pool** 0x4db8f0: 128 records of 0x78 bytes; kind +0 (0 picture, 1 text, 2 filled rect,
  -1 free), screen rectangle, flags +0xa (bit 0 selectable), colours (RGB565) and two tweens (position
  and colour, ms-based, run in 0x44db80). API: picture 0x44d3a0 (x, y, tga), text 0x44d270
  (string, font, x, y, colour, hover colour, flag), selectable 0x44d6c0, set colour 0x44d630,
  move 0x44d700, hover look 0x44d7b0, change text 0x44d410, number/text entry 0x44d8a0 **[v]**.
* **Input**: mouse only for navigation. The hit test uses the mouse position 0x4d4f54/0x4d4f58;
  a click is a new left-button press (0x4d4f5c with 0x4d82b4) **[v]**. Keyboard (char 0x4d4ae4)
  is used only in text/number entry (Esc, Enter, Backspace, 0-9, printable) and as "any key"
  on some screens (0x401fab, 0x405f9a, 0x4069ab, 0x406ce8) **[v]**. The main menu loop has no key test.
* **Text**: `Arcade\arcade.txt` (153 lines `n,"text"`, loaded by 0x44cf60 into 0x4db4d8, lookup
  0x44cf30); fonts `Arcade\font1.tga` (0x4db8d8) and `font2.tga` (0x4db8dc, used for all menu text),
  8-bit greyscale TGA, glyph extents found by scanning columns (0x44e410), tinted by the widget
  colour **[i]**. Cursor `Arcade\cursor.tga`.
* **Drawing**: 16-bit DirectDraw surface, dirty rectangles; full redraw rectangle 0..639 x 0..479
  (0x44de93) and all positions are fixed 640x480 coordinates **[v]**.
* **Sound**: no front-end sound effects are referenced by n2_arc (no `FE_Sound` name in the exe) **[v]**;
  music is CD audio via MCI (`N2CDA.dll` serves `Music\TrackNN.wav`).

## 4. Legacy look: assets (names and formats only)

n2_arc, all TGA inside SYN containers: `Arcade\Backs` (18 backgrounds: Start, arcade, AnMeld,
fertig, Ghost, Gover, loading, netwait, Netzwerk, NeuAuto, NeuLevel, Optionen, Ranking, Replay,
Rergeb, steuer, viewer, dummy), `Arcade\Backs\Strecken` (12 scenario backgrounds), `Arcade\Balken`
(title bar `big_ol1`, list bars `small_l1..5`, `small_r1..5`), `Arcade\Buttons` (ok, cancel,
rennen, Pf_ho, Pf_ru; each with a `_` hover variant), `Arcade\font1/font2/cursor`, `arcade.txt`,
`Arcade\Replays\fertig.rpy`, `gover.rpy` (animated backgrounds). Colours: text white 0xffff, hover
orange 0xfe00, title 0x7ff, disabled grey 0x8410 (RGB565).

n2_std (career look, much richer): `Sp_Start`, `Sp_Menue`, `MSchaft`, `RennPlan` (+Pins, RFlaggen),
`Rennstar`, `Statisti`, `Tabellen`, `Abstimm` (+ZS_Ikons), `FahrKauf` (+CarRepla .rpy, Detailan,
Fzeuge_d/h), `Verkauf`, `Reparatu`, `Tune_upS` (+ASBalken, Stillpic), `Sponsor`, `Gegner`
(+gru_foto, Klassen, SponGraf), `S_USicht`, `Sonstige` (bars, threads, menus, arrows, requesters);
TrueType fonts `FONTS\*.TTF` (Revel, Surreal, Crill, Comaro, Futoral; 27 sizes in `NICE_2.ini`
`[Fonts]`); menu sounds `FE_Sound\{Cancel,Klick,Menu,Select}.wav`; videos (below).

## 5. n2_std vs n2_arc

**Size**: n2_std .text is 0x15f292 bytes vs 0x66226; .rdata 0x1803c vs 0x25bc. Both have the same
4 KB .rsrc, so the extra size is code (C++ UI runtime with exceptions and iostreams, career logic;
source names in strings: `Frontend\DLEProject.cpp`, `NICE2Handler.cpp`, `N2Logik\N2Saison.cpp`,
`Spielstaende.cpp`, `Training.cpp`) **[v]**. Media are separate files, not embedded **[v]**.

**Engine match**: options block and registry routine are the same code moved by +0x121460 (std
options word 0x5ef29c, registry read 0x440ef0) **[v]**. Pattern match of 48-byte prologues (absolute
addresses masked): road_segment, car set-up, registry, rand, file open, main, recorder, playback,
give-items found in std; the physics step (std 0x4273a0, stack frame 0x33c instead of 0x354),
AI, lap, session start and race function differ, so n2_std is a different compile of the race
code. The ports are verified against n2_arc only **[v]**.

**Race code, second look** (whole-function match by float constants, immediates and call counts;
arc -> std): physics step 0x431a80 -> 0x4273a0, AI 0x429570 -> 0x41f770, lap 0x426ee0 -> 0x41d4e0,
ranking 0x427520 -> 0x41dac0, pit 0x4290f0 -> 0x41f380, speed plan 0x42ba30 -> 0x4217d0, controls
0x428340 -> 0x41e780, race set-up 0x423080 -> 0x4198c0, car set-up 0x424c50 -> 0x41b3a0, level
loader 0x42ec60 -> 0x4246f0, road_segment 0x4169d0 -> 0x40de70, slipstream 0x43a060 -> 0x42e850.
Findings: (1) car set-up and pit have identical constants, immediates and call counts; race set-up
has the same floats but other offsets (std keeps the race state in a heap object, `[0x658ae0]`,
options word at +0x99ac, gravity +0x99c8, grip +0x99ca, set from n2game.opt by 0x45f720).
(2) std's compiler turns divisions by constants into multiplications by the reciprocal (/4096,
/256, /255, /3.6, /900, /2400, /3500, /3700, /150, /128, /320, /25.775 in physics, ranking,
controls, level loader): not bit-identical in general, so arc and std drift apart in the last bits
even with the same logic. (3) Layout: level loader record stride 0x138 in arc vs 0x134 in std
(51 uses), physics frame 0x354 vs 0x33c, road_segment locals 156/148 vs 140/132.
(4) The constants an earlier version of this note listed as "only in std" (ranking 15000, AI
+-40 / 200 and others) are not evidence of new logic: arc holds the ranking and AI values as
immediates in the code. The comparison by running both originals on the same state is in
[std_vs_arc.md](std_vs_arc.md).

**Front end**: n2_std's menus are data-driven: a "DLE-Project v4" file (`nice_2.dat`, LZW
compressed; `loader.dat` for the loading screen) holds 78 dialogs with scenes, hotspot masks,
labels, edit fields, sub-dialog bindings to database tables, one-bit animations, videos, and 29
embedded tables including the language table; one C++ handler per dialog (`LH_*`) reacts to hotspot
clicks and opens the next dialog **[v]**. Format in [formats.md](formats.md#nice_2dat-n2_std-front-end-project),
reader `tools/std_menus.py`, tree in section 7. Text is drawn with GDI TrueType (`CreateFontA`, `TextOutA`).

**Video/audio (n2_std)**: AVIs played through DirectShow multimedia streaming (`CoCreateInstance`,
IAMMultiMediaStream / IGraphBuilder error strings) **[v]**. Files: `DivAVIs` (MS Video 1, 320x240,
with sound: intros n2_intro/SpIntro/MByte/synetic, winners, game over, key cut-scenes),
`EddiAVIs` (Cinepak, 140..320 px wide: the helper "Eddi", triggered per dialog through the
EddiDB / EreignisMedien tables, `LH_EDDIHILFE`), `Sponsor\SponAVIs` and `Tune_upS\TuneAVIs`
(Cinepak 320x240, sponsor and tuning-part clips) **[v]** codecs from file headers; triggers in
section 7.
n2_arc plays no video: `n2_intro.avi` is only probed to find the CD/install folder (0x41e074) **[v]**.
Both use CD-audio music via MCI, during the race only; std adds the `FE_Sound` clicks (table
`EreignisMedien`, section 7).

**Screens only in n2_std** (dialog ids `LH_*`): intro/start (SPIELINTROS, SPIELSTART), save games
(SPIELSTANDMENU, `saved\*.sav`), game modes (SPIELMODI), championship career (ANMELDUNG,
FKLASSENAUSWAHL, RENNPLAN, RENNWOCHE, RENNSESSION, RENNCALC, RENNTABLE, AFTERTABLE,
SAISONVERLAUF, SAISONSTATISTIK, KLASSENGEGNER, GEGNERPROFIL, FIRMENPROFIL, KONTOAUSZUG),
economy (FAHRZEUGKAUF, FAHRZEUGZAHLUNG, FZZULASSUNG, FPVERKAUF, FPARKREPARATUR, KAUFOPTIONEN,
SPONSORING, SPONSORVERTRAG), car work (3DVIEWER, FAHRZEUGDATEN, FAHRZEUGEDIT, AUTONAMEOPTIONEN,
CARTUNE, CARKIT, ABSTIMMUNG, FABSTIMMUNG, ZSABSTIMMUNG), just-for-fun race (AUSWAHLJFFRACE,
JUSTFORFUNRACE), training (TRAINING, OPTTRAINING: ghost laps), option pages (SPIELOPTIONEN,
TECHOPTIONEN, OPTIONENRENNEN, OPTRENNEN2..4, RVRENNOPTIONEN, STATOPTIONEN, TABELLENOPTIONEN,
VERLAUFOPTIONEN), REKORDTABELLE, SUPPORT, multiplayer (MSHAUPTMENUE, MSANMELDUNG, MSMVERBINDUNG,
MSSPIELMODUS, SESSIONAUSWAHL, SESSIONMITFAHRER). Extra stored data: `n2game.opt` (all game and
race options, 0x70 bytes, layout in [formats.md](formats.md#n2gameopt-n2_std-game-options)) **[v]**,
`*.n2u` update requests **[v]** name, contents open.
**Only in n2_arc**: arcade game with levels and Hall of Fame, time attack best race / best lap screen.
**Both**: track choice (scenario, variant, mirror/reverse), car choice, options switches, controls,
replay archive, multiplayer lobby, results.

The merged-menu proposal is in section 8.

## 6. Usability observations

* n2_arc: mouse-only navigation (verified); no keyboard or gamepad focus, no Esc for back. n2_std:
  Esc = back and Enter = next on the race set-up and multiplayer pages only, F1 help, F8 version,
  F12 screenshot; the rest is mouse-only. Side menus open when the mouse touches the screen edge
  (x < 2 page options, x > 638 main menu), with no visible hint **[v]**.
* n2_std shows controls that do nothing: the five CD-music boxes of the tech options, and the time
  trial switch, for which no writer was found.
* Fixed 640x480 layout (verified); the race resolution is set outside the game.
* Graphics, sound volumes, view distance and grip exist only in the registry / N2_Setup (verified
  names, no menu label).
* Replay Delete has no confirmation text among its labels **[i]**; quitting from the main menu is one
  click on Cancel without a question **[v]**.
* Numbers are typed as digits and silently clamped (laps 3..24) **[v]**; options are 27 switches on one
  page without grouping or help **[v]**.

Ideas: one front end with keyboard/gamepad focus and Esc = back; scalable layout that draws the
original backgrounds letterboxed at 4:3; settings page that covers the registry-only values;
confirmation for delete and quit; grouped options with short help; reuse arcade.txt and the std
language table for German/English.

## 7. n2_std menu tree (from nice_2.dat)

`tools/std_menus.py <game dir> --exe` prints the tree (dialog -> components with rectangle, text,
hotspot, bindings, media -> actions); `--json` for tools, `--check` for the consistency checks.
Size: 25 groups, 78 dialogs (72 with a handler, 74 handlers in the exe), 6204 components,
76 scenes with a hotspot mask, 1186 hotspots, 57 distinct dialog names opened by code (all
resolve). Navigation is by hotspot: the scene mask gives the index, the
handler compares it and opens a dialog by its tree name. Side menus (158x480: main menu, race
options 1..4, statistics/table options) sit next to a 640x480 content dialog. Hotspot numbers below
are the mask values; "code" = transition without a hotspot compare (after a race, timers, requesters).

```
STARTDIALOG (Spielstart)                       title screen with text links
 ├ 1 single player ─> SPIELMODI                ├ 4 intro videos ─> SPIELINTROS (Eddi, Synetic, thanks: 5..7)
 ├ 2 multiplayer ─> MSMVERBINDUNG              ├ 9 spectator mode   ├ 10 car editor ─> FAHRZEUGEDIT
 ├ 11 replay archive ─> REPLAYARCHIV           ├ 13 record tables ─> REKORDTABELLE (14 highscore)
 └ 15 game options ─> SPIELOPTIONEN
SPIELMODI: 1 championship (5 new game ─> ANMELDUNG ─> AUSWAHLMS (league) ─> career,
           6 load game ─> SPIELSTANDMENU), 7 just-for-fun race ─> AUSWRENNMODUS,
           3 training / time attack ─> TRAINING, 4 nickname entry, 10 back
AUSWRENNMODUS (race mode): standard race, fox hunting, shoot-out fox hunting, death match
   ─> FZZULASSUNG (class race, type race, all-class) ─> FKLASSENAUSWAHL (Premium, Classic, Bonsai,
   Special racer, Shoot-out racer) ─> AUSWAHLJFFRACE (opponents count, strength, grid position;
   1 track ─> STRECKENAUSWAHL: 4 scenarios x 4 variants, mirrored/reversed) ─> JUSTFORFUNRACE
   (car choice, 12 ─> MS3DVIEWER) ─> LOADSCREEN ─> race ─> RENNTABLE / AFTERTABLE (code)
TRAINING (ghost lap / time attack) + side menu OPTTRAINING (transparent ghost, direction, mirror,
   time of day / weather 8..14); 14 track ─> STRECKENAUSWAHL
Career main menu HAUPTMENU (side menu): 1 race planning ─> RENNCALC (calendar, 1..8 ─> RENNPLAN
   ─> RENNWOCHE race weekend ─> RENNSESSION/LOADSCREEN), 7 training, 2 buy car ─> FAHRZEUGKAUF
   (KAUFOPTIONEN, FAHRZEUGZAHLUNG, FAHRZEUGDATEN, 3DVIEWER), 3 tune-up shop ─> CARTUNE / CARKIT
   (+FLC variants, ZSABSTIMMUNG extras set-up), 4 set-up ─> FABSTIMMUNG / ABSTIMMUNG, 6 repair
   ─> FPARKREPARATUR, 5 sell ─> FPVERKAUF, 11 season ─> SAISONSTATISTIK (5 ─> SAISONVERLAUF,
   6 ─> GEGNERPROFIL), 13 statistics ─> REKORDTABELLE, 14 sponsoring ─> SPONSORING
   (SPONSORVERTRAG, FIRMENPROFIL), 8 account ─> KONTOAUSZUG, 10 opponents ─> KLASSENGEGNER
   ─> GEGNERPROFIL, 16 replays, 17 options ─> SPIELOPTIONEN, 18 game menu ─> SPIELSTANDMENU
   (save/load), 19 car editor, 21 next race (shown when the calendar has one)
   side menus of race planning: RENNOPT, OPTIONENRENNEN ─ OPTRENNEN2 ─ OPTRENNEN3 ─ OPTRENNEN4
Multiplayer: MSMVERBINDUNG (6 DirectPlay services) ─> MSANMELDUNG ─> SESSIONAUSWAHL ─> MSSPIELMODUS
   ─> AUSWRENNMODUS / SESSIONMITFAHRER ─> AUSWAHLSONST ─> STRECKENAUSWAHL ─> race; MSHAUPTMENUE
   is the multiplayer career side menu (RENNSESSION, RVRENNOPTIONEN)
Options group (640x480, cross-linked by 32..35, 64 = back to STARTDIALOG): SPIELOPTIONEN,
   TECHOPTIONEN, SPIELSTEUERUNG, SUPPORT
Requesters: RTYPSICHER (are you sure), RTYPFRAGE, RTYPFEHLER, EDDIHILFE (Eddi help video),
   texts from the Requester table; LOG / ERROR windows without handler
```

**Options in n2_std** (all stored in `n2game.opt`; offset, range, default and the race value each
one feeds in [formats.md](formats.md#n2gameopt-n2_std-game-options)):

| Page | Options (hotspot) |
|---|---|
| Game options (SPIELOPTIONEN) | difficulty fixed (1) with percentage (5) or dynamic (2); per-class difficulty for Premium / Classic / Bonsai with league status (3/4) |
| Tech options (TECHOPTIONEN) | Eddi full-screen animations (8), Eddi game help (9), mouse tooltips (10), sound effects (11), restore record table (17); CD music (12) with tracks 1..4 by genre (13..16) is drawn but has no code |
| Controls (SPIELSTEUERUNG) | device: joystick (18), wheel (19), keyboard (20); 15 binding slots (10..24 text `|:SpS_SlotN|`), scroll arrows (1/2, 8/9) |
| Race options 1 | race length in laps (1/2) or metres (3/4); warm-up (5), time trial (6), nitro booster (7); allowed time of day / weather: morning, day, evening, night, rain, fog, snow (8..14) |
| Race options 2 | camera outside / bonnet / driver (16..18); full HUD (19), track map (20), rear mirror (21), driver names (22), arrows (23), km/h or mph (24) |
| Race options 3 | keyboard or joystick/wheel (27), forward/reverse gear keys (28), manual or automatic (29), realistic (30) or arcade (31), gravity (32/33), grip % (34/35), high detail (36), paint effects (37) |
| Race options 4 | track sounds (40), CD music (41), radio with Eddi (48), tree collision (42), opponents wait (43), replay recording (44), skid marks (45), dust clouds (46) |
| Training options | transparent ghost (16), reverse direction (17), mirrored (18), conditions (8..14) |

Race options 1..4 plus the training page cover all of n2_arc's 24 switches and 3 numbers;
n2_std adds the camera default, race length in metres, allowed weather sets, difficulty
modes, Eddi/tooltip/CD-track choices. There is **no** graphics, resolution or volume page in either
exe (both use `N2_Setup.exe` / registry); n2_std's "audio/video" extras are the video player
(intros, Eddi clips, sponsor/tuning AVIs) and the CD-track choice.

### Events

Every handler has one event function (vtable slot 5). Event record: code +8, word value +0xc, long
value +0x10, mouse x / y +0x18 / +0x1c. Window messages become events in 0x4a9310 **[v]**:

| Code | Trigger | Use by handlers |
|---|---|---|
| 0 | other window message | none on purpose |
| 1 | mouse move | side menus (screen edge, leaving the menu) |
| 2, 3, 4 | left button down, up, double click | turned into 8 and 9 by the scene |
| 6 | key down (+0xc = key) | base handler 0x47a9c0: F1 help requester, F8 version text, F12 screenshot; lists (delete save game) |
| 7 | mouse over a hotspot (scene 0x491280, +0x10 = index) | hover picture and sound, side menus |
| 8 | hotspot click | nearly all navigation and options |
| 9 | hotspot double click | lists |
| 0xb | idle, no input queued (0x4aaccf) **[i]** | Eddi help after a pause (0x47a5b0); LOADSCREEN runs the race in it |
| 0xe / 0x11 | close / open dialog +0x10 | run loop 0x4ad440: 0x11 *replaces* the dialog |
| 0xf | play event media | base handler 0x479b30 (EreignisMedien) |
| 0x10 | dialog opened (posted once by the run loop) | fill fields, start timers and clips |
| 0x12 | character typed (+0xc) | Esc = back, Enter = next on race set-up and multiplayer pages |
| 0x13 | mouse event passed on to a child component (0x4adcd5) **[i]** | |
| 0x14 | video finished (0x4b2e9b, 0x4b3397) | next intro, next Eddi clip |
| 0x15 | timer tick (timer object 0x52efd0) | SESSIONMITFAHRER 64 ms, SESSIONAUSWAHL / RENNSESSION / JUSTFORFUNRACE 128 ms (poll the session), 3DVIEWER 4 ms (rotate) |
| 0x16 | refresh unit texts (0x478e30) | kW / km/h fields |
| 0x17, 0x19, 0x1a, 0x1b, 0x2b7f | engine-internal (child started, queue flush, dialog switched, sub-object registered) | |
| 0xdf17 | session lost, posted by SESSIONAUSWAHL itself (0x4daeb4) | requester SessionEnde, then event 0x11 without a target: the dialog ends (0x4da653..0x4da661) |
| 0xedf6 | one 4 s timer of SPIELMODI (0x4d37f0) | a pause clip of Eddi |

### Transitions

`std_menus.py <game dir> --graph` prints all of them (542 edges with trigger and address). How a
dialog can change, all **[v]**:

* **Open** (0x474280 + event 0x11): replaces the dialog. A lookup of HAUPTMENU returns MSHAUPTMENUE
  while the variable `MehrspielerModus` is TRUE (0x4743d4).
* **Side menu** (0x47a120): shown over the content dialog (0x65bf3c). The mouse at x > 638 brings the
  main menu, x < 2 the option page of the dialog; leaving the menu returns to the content.
* **Page redirect** (0x47c100 sets `RedirectToDialog`, 0x47be90 follows it): paging between race
  options 1..4.
* **Back** (0x47c130 pushes a name, 0x47c1e0 reads it): only REKORDTABELLE, REPLAYARCHIV and
  FAHRZEUGEDIT use it; every other "back" has its target in code.
* **Requester** (0x479ea0): modal question, warning or help from the `Requester` table (31 rows:
  key, dialog, texts, default answer, Eddi clip).
* Values travel through named variables (store 0x65c320: `Spielmodus`, `IstEinzelRennen`,
  `CallingFrom`, `IsVeranstalter`, `SessionAuswahlModus` ...).

Reachability: 76 of the 78 dialogs are reached from STARTDIALOG. `FoxHuntSession` (no handler, never
opened) and `RTypKosten` (a requester type no table row uses) are dead. LOGWINDOW is only a debug dump
of the car market, opened by typing in FAHRZEUGKAUF. The graph follows compares in linear order and
gives the edges of shared helpers to every caller, so it may contain edges that never happen (for
example the season-end edges of 3DVIEWER) **[i]**.

Transitions without a click **[v]**:

| From | Trigger | To |
|---|---|---|
| program start (0x519850) | nice_2.dat loaded | STARTDIALOG |
| LOADSCREEN | idle: loads, runs the race, shows the result clip | RENNTABLE (0x4e71be) |
| RENNTABLE (next) | new record | requester RekordEintrag |
| | quick race | requester noch1JFFRace: STRECKENAUSWAHL or SPIELMODI |
| | multiplayer single race | requester noch1MSRace: AUSWRENNMODUS or SESSIONAUSWAHL, or SessionEnde |
| | championship | AFTERTABLE or RENNCALC |
| AFTERTABLE (next) | races left / season over | RENNCALC or RENNSESSION / requester SaisonEnde, SAISONSTATISTIK |
| RENNWOCHE, RENNCALC (48) | season over | league requesters (LigaAufstieg / Erhalt / Abstieg, class champion, DankeEddi), then AUSWAHLMS, SPONSORING or SAISONSTATISTIK |
| SESSIONAUSWAHL | timer: host started the race | LOADSCREEN (0x4dc13c) |
| SPIELINTROS | Esc or click 8 | STARTDIALOG |

### Career and economy

* **Save games** `saved\<name>.sav` (list: SPIELSTANDMENU from `saved\*.sav`; save 0x4c77a0, load
  0x4c5e40): a text header of `name=value` pairs (slot name, date, season number, money, score, league
  and place per class, races driven and won, owned classes), the marks `::PatchLevel` and `::eop`, then the
  document `Nice2Doc1` with the run-time tables and object stores written by 0x4c7c10 **[v]** for the
  parts, **[i]** for the exact order; no field-by-field format yet. New saves should use an own format.
* **Money** is the field +0x18 of the driver object (0x4fae44 shows it as `SpBargeld`); bookings go to
  the table `Kontoauszug` (screen KONTOAUSZUG). The starting capital is the constant `STARTKAPITAL`.
* **Constants** are rows of the table `SV` (38): starting capital, a factor per league,
  season prizes per class place, prizes of fox hunt and death match, opponent strength limits per
  league, sponsor factors, units, time-trial base. A front end must read them from the game file.
* **Tables**: `AutoDB` (car models), `Fahrzeugmarkt` (offers), `FuhrPark` (owned cars), `Tuningteile`,
  `Sponsoren` / `Sponsorvertrag` / `Sponsoring`, `FahrerDB`, `Rennkalender`, `Saisonstatistik`,
  `Saisonverlauf`, `Rekorde` (records per scenario, variant, direction, mirror; query at 0x481972).
* **Purchase flow**: FAHRZEUGKAUF / FAHRZEUGDATEN (6 test drive: requester Probefahrt, or keinMoos =
  not enough money; 8 buy) ─> FAHRZAHLUNG (payment, trade-in) ─> set-up or main menu. Entering a race
  costs transport (requester Transportkosten); without a car: keinFahrzeug.
* **Leagues** Rookie, Amateur, Pro, Master per class: promotion decides at season end (0x47cb10,
  0x47d150, 0x47d840).

### Multiplayer flow (menu side)

```
MSMVERBINDUNG service ─7─> MSANMELDUNG (name, national; 9 sets IsVeranstalter = host?)
  host   ─> SESSIONMITFAHRER (drivers joining, 64 ms poll) ─9─> FIRMENPROFIL (sponsor) ─4─> MSSPIELMODUS
            ─1─> AUSWRENNMODUS ─> FZZULASSUNG / FKLASSENAUSWAHL ─> AUSWAHLSONST (opponents, strength)
            ─1─> STRECKENAUSWAHL ─1─> SESSIONAUSWAHL (mode RENNSESSION)
  client ─> SESSIONAUSWAHL (mode AUSWAHL: pick a session) ─9─> FIRMENPROFIL ─4─> SESSIONAUSWAHL (RENNSESSION)
both: SESSIONAUSWAHL polls every 128 ms ─> LOADSCREEN ─> race ─> RENNTABLE ─> "one more race?"
      (mode NOCH_EIN_RENNEN) ─> AUSWRENNMODUS / SESSIONAUSWAHL, or SessionEnde
```
MSSPIELMODUS sets `Spielmodus` 3 or 1 (0x4dc521, 0x4dc540). RENNSESSION with the side menus MSHAUPTMENUE
and RVRENNOPTIONEN is the lobby between races, JUSTFORFUNRACE the car choice. The links are **[v]**
(graph), the split into host and client is **[i]** from the variables tested next to the opens.

### Video, sound and music triggers

Clips are chosen by group from the table `EddiDB` (95 rows; a random clip of the group **[i]**):

| When (code) | Groups |
|---|---|
| STARTDIALOG extras, SPIELINTROS (0x4d6950..0x4d7bc0) | EddiHimself, Synetic, Firmen, Spielintro, Sequenz1..7; ArcadeIntro |
| SPIELMODI: opened / 4 s without a click / choice | Spielstart / SpStartPause / SpStartMSchaft, SpStart1Rennen, SpStartSpStand |
| after the race, in LOADSCREEN (0x4e7100) | Sieger1..3, Looser, or the Eddi clips RPlatz1..8, RAbbruch (aborted), Wrecked |
| season end (0x47cb10, 0x47d150, 0x47d840, 0x4fe100) | MSchaftPlatz*, KlassenMeister, KeyRookie..KeyMeister (new league), KeinLigaAufstieg, Spielziel, DankeEddi |
| requesters | the clip named in the `Requester` row |
| FIRMENPROFIL, CARTUNEFLC / CARKITFLC, GEGNERPROFIL, TRAINING | clip of the sponsor, the tuning part, the driver, a fixed clip |

SpStartArcade has no reference in n2_std; the files behind Sequenz1..7 are not part of the GOG
install. Sounds come from `EreignisMedien` (83 rows per dialog: action 2 hover, 3 click on the hotspot
in `Parameter`, 5 side menu shown): the four `FE_Sound` files only. Eddi's full-screen clips, help,
tooltips and front-end sounds follow the tech options.

**CD music** (arc 0x454bb0, std 0x44b200) is the same in both **[v]**: when the option bit 0x4000 is
set, a race starts one of CD tracks 1..4 at random, never the same twice in a row, and the next one when
it ends. The flag that turns the random choice on is fixed to 1. The five CD boxes of n2_std's tech
options are drawn but their hotspots have no code, so there is no track choice to port.

## 8. Merged menu tree (arc + std)

Built so far in `game/menu.c`: see [renderer.md](renderer.md), section Menus.

Marks: **A** = only in n2_arc, **S** = only in n2_std, **B** = both (possibly in different form),
**N** = new. Right side: the original screens an entry replaces (std dialog names in capitals).

```
Start                                            B  main menu 0x401050 / STARTDIALOG
├ Career                                         S  championship mode of SPIELMODI, HAUPTMENU
│ ├ New game                                     S  ANMELDUNG, AUSWAHLMS, SPONSORVERTRAG
│ ├ Load / save / delete                         S  SPIELSTANDMENU
│ ├ Race planning                                S  RENNCALC, RENNPLAN, RENNWOCHE, RENNOPT
│ ├ Garage: buy, pay, sell, repair               S  FAHRZEUGKAUF, KAUFOPTIONEN, FAHRZAHLUNG, FAHRZEUGDATEN,
│ │                                                 FPVERKAUF, FPARKREPARATUR
│ ├ Tuning and set-up                            S  CARTUNE(FLC), CARKIT(FLC), ABSTIMMUNG, FABSTIMMUNG, ZSABSTIMMUNG
│ ├ Money: account, sponsors                     S  KONTOAUSZUG, SPONSORING, FIRMENPROFIL
│ └ Season: standings, course, opponents         S  SAISONSTATISTIK, STATOPTIONEN, SAISONVERLAUF, VERLAUFOPTIONEN,
│                                                   KLASSENGEGNER, GEGNERPROFIL, AFTERTABLE
├ Arcade game                                    A
│ ├ New: name, races per level, race type        A  0x407710
│ ├ Continue                                     A  AutoSave, 0x4050d0
│ └ Placement, new car, new level, end screens   A  0x408d20, 0x406b70, 0x406d10, 0x409490, 0x4095f0
├ Quick race                                     B  single races / AUSWRENNMODUS
│ ├ Race mode: standard (B); fox hunt, shoot-out fox hunt, death match (S)
│ ├ Admission: class, type, all classes          S  FZZULASSUNG, FKLASSENAUSWAHL
│ ├ Opponents: number, strength, grid place      S  AUSWAHLJFFRACE
│ ├ Track: scenario, variant, mirror, reverse    B  0x402a00 / STRECKENAUSWAHL
│ └ Car: class, sponsor, type, rotating view     B  0x4060a0 / JUSTFORFUNRACE, 3DVIEWER, MS3DVIEWER
├ Time attack and training                       B  0x403ea0 (best race, best lap, ghost list) / TRAINING, OPTTRAINING
├ Multiplayer                                    B  0x401500, 0x401b20 / MSMVERBINDUNG .. SESSIONAUSWAHL, AUSWAHLSONST,
│                                                   RENNSESSION, MSHAUPTMENUE, RVRENNOPTIONEN; network part N
├ Replays and records
│ ├ Replay archive: play, rename, delete         B  0x407f20 / REPLAYARCHIV
│ ├ Record tables per track                      S  REKORDTABELLE, TABELLENOPTIONEN
│ └ Hall of Fame (arcade)                        A  0x409180
├ Extras
│ ├ Intros and clips                             S  SPIELINTROS
│ ├ Car editor (names)                           S  FAHRZEUGEDIT, AUTONAMEOPTIONEN
│ └ Credits / support                            S  SUPPORT
├ Settings                                       B  0x403020 / SPIELOPTIONEN, TECHOPTIONEN
│ ├ Race
│ │ ├ laps, gravity, warm-up, nitro, opponents wait, tree collision, acceleration    B
│ │ ├ damage                                     A  (always on in n2_std)
│ │ ├ race length in metres, allowed conditions                                              S
│ │ ├ grip                                       S  (n2_arc: registry only)
│ │ └ difficulty: fixed % (B: n2_arc's opponent strength), dynamic per class (S)
│ ├ Display in the race
│ │ ├ HUD, map, mirror, names, arrows, km/h or mph, detail, paint, replay dust and skid marks   B
│ │ ├ transparent ghost, replay recording                                                    B
│ │ └ start camera                               S  (n2_arc has the same race value, no menu entry)
│ ├ Controls: device, bindings, gear keys, automatic     B  0x403560 / SPIELSTEUERUNG, OPTRENNEN3
│ ├ Sound: track sounds, CD music, radio         B;  menu sounds S;  volumes, choice of music N
│ ├ Graphics: resolution, renderer, view distance        N  (registry / N2_Setup)
│ └ Help: Eddi, tooltips, full-screen clips      S
└ Quit                                           B  (with a question, as in n2_std)
After every race: results                        B  0x408840 / RENNTABLE; then back to the mode's own flow
```

Screens without a counterpart in the other game: **n2_arc** arcade sign-up, arcade game, new car, new
level, placement, finished / game over, Hall of Fame. **n2_std** the career, garage, money and season
groups, race modes and admission, record tables, car editor, intros, tech options, help. Dropped in
the merge: FoxHuntSession, RTypKosten, LOGWINDOW (dead or debug), the CD-track boxes, the side menus as
a *mechanism* (opened at the screen edge); their entries are in the tree above.

Values: both games feed the same race set-up, so one settings store is enough. Use n2_std's field list
(formats.md) plus n2_arc's extra switches (damage, deformation) and write n2_arc's
options block from it. Ranges differ: laps 3..24 in n2_arc, 3..20 in n2_std; opponent strength 20..100
in n2_arc, limits per league in n2_std; gravity 100..300 in both.

Rules for the redesign: one front end with keyboard, gamepad and mouse; Esc = back and Enter = next
everywhere; a visible menu instead of the screen edges; a question before quit, delete and overwrite.

Data for the career part comes from nice_2.dat's tables (cars, drivers, tracks, sponsors, tuning
parts) at run time; the opennice front end reads them with `std_menus.py`'s `Project` class instead
of shipping them.

**Still open** (no effect on the tree): the exact byte format of the `.sav` documents, the bytes +0x69..+0x6c
and the missing writer of +0x29 in `n2game.opt`, the content of `*.n2u`.
