# Race code: n2_std vs n2_arc

Question: does a merged release need an option "std / arc race behaviour"? Only if the two
executables differ by more than rounding.

**Answer: no such option is needed.** In every routine that was run, both compute the same thing up
to rounding. Between menu and level load one real difference was found: std always switches damage and
deformation on, in arc they are menu options. The std-only modes, distance races and difficulty steps
are front-end inputs to race code that arc has as well.

Addresses are for the German GOG build 1.0.4, arc first, std second. Evidence marks:

* **[emu]** both originals run in `tools/x86emu.py` on the same translated state, results compared
* **[code]** disassembly compared (constants, calls, order), not run
* **[i]** inferred from reading, not confirmed
* **[open]** not checked

## Method and limits

* Function map: known pairs spread through the call graph, checked by float constants, immediates and
  instruction sequence.
* State map: arc's .bss moves to std in three blocks: 0x47bd70..0x4c6740 by +0x11fde0,
  0x4cbe00..0x4d8350 by +0x11b460, 0x4d8898..0x53e914 by +0x11b220. The car record (0x778 bytes,
  0x4ab8d8 / 0x5cb6b8) and the driver record (0x174 bytes, 0x4c5b2c / 0x5e590c) have the same layout.
* Emulator run: a recorded arc race state is changed at random and copied to the std layout with
  pointers translated. Both routines run, then every word either side wrote and every stubbed sound /
  recorder / network call is compared.
* Negative control: single std constants scaled by 1.0001 (physics 1.001). Changes to constants the
  trials use show up: 2 of 5 tried for the AI, 3 of 5 speed plan, 3 of 3 pit, 3 of 3 lap, 12 of 25 for
  the physics step with only 12 trials. The others were not used by those trials or only feed a
  comparison or an integer. So a clean run says nothing about code it did not reach; the coverage
  column gives arc instructions reached / total.
* The emulator keeps x87 registers as doubles, so last-bit differences of the 64-bit results of
  fsin / fcos / fpatan do not show. The states come from few recorded races. No live std race was run.

Why the bits differ at all: std uses inline x87 instructions where arc calls the C runtime, multiplies
by reciprocals (1/10, 1/3.6, 1/255 ...) where arc divides, schedules sums in another order, and keeps
some intermediates in registers that arc rounds to float32.

## Emulator results

"Identical" counts trials where every word was bit-equal. No integer, flag, item, state or
random-seed field differed in any run unless noted.

| Routine | arc | std | Trials | Identical | Coverage | Largest difference |
|---|---|---|---|---|---|---|
| Physics step, single | 0x431a80 | 0x4273a0 | 2900 | 0 | up to 4956/7307 | position 7.6e-6; 0.5 in +0x248 (relative 7e-4), see below |
| Physics step, chained | | | 90 | 0 | 5194/7307 | see below |
| Driver AI (item calls stubbed) | 0x429570 | 0x41f770 | 1500 | 918 | 2155/2379 | steering 1.2e-7 |
| Speed plan | 0x42ba30 | 0x4217d0 | 500 | 468 | 291/294 | 3 ulp |
| Lap and timers | 0x426ee0 | 0x41d4e0 | 1500 | 930 | 400/425 | 0.07 in 11243 (lap position) |
| Ranking, catch-up | 0x427520 | 0x41dac0 | 1500 | 1498 | 161/161 | 1 ulp |
| Pit | 0x4290f0 | 0x41f380 | 1500 | 1416 | 227/227 | 1 ulp |
| Slipstream | 0x43a060 | 0x42e850 | 1500 | 1500 | 148/148 | none |
| Road extents | 0x428ee0 | 0x41f1e0 | 400 | 111 | 163/163 | 1 ulp |
| Controls | 0x428340 | 0x41e780 | 400 | 199 | 798/798 | steering 8.9e-8 |
| Item fire | 0x442b50 | 0x436cb0 | 1700 | 1686 | all but the parts below | 9 ulp |
| Item use | 0x443ef0 | 0x438040 | 900 | 900 | 21/71 | none |
| Running items | 0x443fa0 | 0x4380f0 | 900 | 876 | 754/853 | 1 ulp |
| AI item choice | 0x42c0f0 | 0x421d90 | 300 | 300 | 649/757 | none |
| Give items | 0x44a1d0 | 0x440ac0 | 300 | 300 | 75/75 | none |
| Effect spawn | 0x447050 | 0x43aea0 | 418 | 418 | 131/132 | none |
| Effect objects | 0x447210 | 0x43b060 | 60 | 17 | 715/750 | about 1 ulp |
| Projectiles | 0x413240 | 0x40acd0 | 200 | 200 | 94/94 | none |
| Mines / pool 5 spawn, frame | 0x444c30, 0x444ef0 | 0x438d00, 0x438fd0 | 200, 200 | 185, 71 | 203/223, 302/302 | 1.5e-5 |
| Pool 8 spawn, frame | 0x445300, 0x4454d0 | 0x439380, 0x439550 | 60, 60 | 60, 17 | 115/143, 666/709 | 1e-5 |
| Pickups spawn, frame | 0x446060, 0x4461e0 | 0x439fe0, 0x43a160 | 32, 16 | 32, 3 | 77/113, 671/739 | 6.1e-5 |
| Smoke, marks, blasts | 0x413690, 0x413840, 0x413350, 0x413620 | 0x40b110, 0x40b290, 0x40ade0, 0x40b0b0 | 400, 200, 200, 200 | 226, 200, 200, 200 | 118/134, rest full | 3.4e-7 |
| Dust, sparks | 0x411460, 0x411020 | 0x409180, 0x408d70 | 300, 300 | 215, 223 | full | 7.6e-6 |
| Rain / snow | 0x412a70 | 0x40a600 | 100 | 41 | 320/320 | 1.5e-4 |
| Target lock | 0x447d00 | 0x43ba20 | 676 | 676 | 211/257 | none |
| Ambient sounds | 0x442130 | 0x436330 | 500 | 500 | 723/723 | none |
| Recorder | 0x43a260 | 0x42e9f0 | 60 | 29 | 705/1419 | quantised fields by 1 unit of 16 bits |
| Playback | 0x43f8f0 | 0x433d20 | 80 | 5 | 1629/1630 | 2.2e-4 |
| Car set-up with car constants | 0x424c50 | 0x41b3a0 | 150 | 19 | all but failed mesh loads | 2 ulp |
| Grid place | 0x425a80 | 0x41c100 | 150 | 134 | 171/173 | 1 ulp |
| Race set-up up to the level load | 0x423080 | 0x4198c0 | 600 | 0 | not counted | only the options word, see below |

Notes:

* **Single physics steps**: five recorded races with one or four cars, three of four trials perturbed.
  Flags, gear and random seed were equal in 2500 of 2500 trials where they were checked separately.
  A few wheel angles (+0x190..+0x19c) differ by 6.283: one side has wrapped the full turn to 0, the
  other is just below it, which is the same wheel position.
* **Chained physics.** The same inputs, up to 100 steps of the player's car alone, each side going on
  from its own result; 560 s limit per seed. Many runs ended early because the fuzzed car left the
  memory in the snapshot. Flags, gear and random seed were equal at every checkpoint:

  | Steps | Runs | Largest position difference |
  |---|---|---|
  | 1 | 90 | 1.3e-6 |
  | 10 | 90 | 0.001 |
  | 25 | 84 | 0.009 |
  | 50 | 37 | 0.019 |
  | 100 | 12 | 0.058, after about 270 units of travel |

  This is the usual growth of a rounding difference. Over a whole race the two would drift apart,
  as two compilers' builds of the same source do, without one being faster [i].
* **Item fire** not reached: the block from 0x443a7f to 0x443dc0 and the network sends (the one at
  0x442d0f and a few short ones). These are [code].
* **Recorder**: those 60 trials use the recorded state. With fully random state (46 trials, all 1419
  instructions reached) fields fed with values far outside their range differ by more.
* **Playback**: in 1 of 80 trials the nearest road point differs, on a random car position [i: a tie].
* **Pool 5, pool 8**: 3 sound / recorder calls had a height of 0 on one side and below 1e-14 on the other,
  2 had a position off by about 1e-5.

## Compared by reading only

| Part | arc | std | Finding |
|---|---|---|---|
| Physics parts not reached above | in 0x431a80 and its sub-routines | in 0x4273a0 | same constants [code] |
| Car against car | 0x427b80 | 0x41e0e0 | same constants [code]; not run separately |
| Level loader | 0x42ec60 | 0x4246f0 | same constants and calls in the same order [code] |
| Normal camera, car sounds | inside 0x41e710 | inside 0x415470 | same constants and calls [code] |
| Network / attract camera | 0x420443..0x42115f | from 0x4170ef | **differs**: arc has extra constants (1.8, 1.5, 60, 5, 10) and calls the look-at matrix twice more. Picture only, same six shot types; details [open] |
| Session start, frame loop | 0x41e710 | 0x415470 | same call order [code] |
| Analog axes, mouse | 0x448e30, 0x4492c0 | 0x43cb10, 0x43cf20 | same scaling [code] |
| Force feedback | 0x448c90 | 0x43c980 | same constants, the 0.9 as a reciprocal [code] |
| Ghosts | 0x43c9c0, 0x43bf40 | 0x431160, 0x4306d0 | same constants [code] |
| Replay start | 0x43cd20 | no pair found | [open] |

An earlier note listed ranking constants (15000, 70, 100, 10), AI values (-40, -30, 15, 200), an
analog-axis scale of 1/32768 and a force-feedback factor 0.9 as new in std. They are not new: arc has
the same numbers as immediates, pushed arguments or divisors, which a search of its constant data misses.

## Real differences

### Damage and deformation

Race set-up in std sets bits 0x20000 (damage) and 0x800000 (deformation) of the options word without
a condition (calls at 0x419a3b and 0x419a46). Arc has no such calls and uses the menu options, whose
defaults are on. With both bits already set, the 600 trials show no other difference in the set-up.
Effect: an arc player can race without damage, a std player cannot.

### What std's front end feeds in [code]

std fills a race block with the layout of arc's options block 0x4d3e14, then calls the same set-up.

| std feature | How it reaches the race code | In arc |
|---|---|---|
| Distance race | 0x47eb10: laps = distance / track length, rounded, 3 to 20; up to 1000 m gives 3; default 15000 m | menu sets 3 to 24 laps; the race still ends by laps in both |
| Fox hunting | engine mode 5 | mode exists in the race code |
| Shoot-out fox hunting | engine mode 5 with items (bit 0x40) | same |
| Death match | engine mode 4 with items | same |
| Opponent strength | fixed percentage, or dynamic per class (0x47e080, limits 40 to 120); career (class + 2) * 20 | menu 20 to 100, same field |
| Warm-up | options bit 0x1000000 | same bit |
| Nitro off | driver's item slot 6 set to 0 at launch (0x45eb86) | no such option found |
| Weather choice | allowed conditions narrow the choice before the race [i] | chosen in the menu |
| Gravity, grip / roll | same two fields | same |

Car and track records have the same layout as far as the race code reads them [code]. The data files
themselves were not compared here [open].

## Summary

| Area | Class | Basis | Option needed? |
|---|---|---|---|
| Physics, AI, speed plan, lap, ranking, pit, slipstream | rounding only | emulator; unreached branches by reading | no |
| Items, pickups, effects, target lock | rounding only or identical | emulator; part of item fire by reading | no |
| Dust, sparks, rain | rounding only | emulator | no |
| Controls | rounding only | emulator; device input by reading | no |
| Recorder, playback | rounding only | emulator; replay start open | no |
| Car set-up, grid | rounding only | emulator | no |
| Ambient sounds | identical | emulator | no |
| Car sounds, normal camera, level loader, session start | same constants and calls | reading only | no sign of a need |
| Network / attract camera | different | reading only | no, picture only |
| Damage and deformation | different behaviour | emulator and reading | yes, as ordinary options |
| Modes, distance, strength, nitro | different input | reading only | front-end settings |

## Recommendation

* Keep one race engine, the ported arc code. Do not add a std / arc physics or AI switch.
* Keep damage and deformation as two normal race options, default on. A "std rules" preset only has to
  force them on.
* Put the std modes in the front end: distance to laps conversion, modes 4 and 5 with the items bit,
  strength up to 120 and the dynamic per-class values, and a nitro switch.
* Bit-exact replay of a recorded std race is not possible with the arc code, because of the rounding.
  Recorded replays are positions, not inputs, so watching them does not need it.

## Still open

* Emulator runs of the normal camera, the car sounds, the level loader and the session start.
* The unreached parts of the physics step and of item fire.
* The network / attract camera's extra shots, the replay start.
* A live std race against an arc race with the same set-up.
