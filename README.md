# opeNice2

An open reimplementation of the racing game **N.I.C.E. 2** (Synetic 1998,
English title *BreakNeck*), built step by step on top of your own copy of
the original game data.

**Status: phase 0 (asset understanding) done, phase 1 (hook DLL) started.** It is not a game yet. What works:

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

* `game/`: `opennice2.exe`, the native program (C, Direct3D 11): races against the
  original's computer drivers with the physics and AI of `engine/`, plays replays, has menus and sound (stereo to 7.1);
  everything from the original files ([docs/renderer.md](docs/renderer.md)).
* `hook/`: `open2h.dll`, loaded into a copy of `n2_arc.exe`; it can run an unattended
  autopilot race and log every physics step ([docs/hook.md](docs/hook.md)). Its
  `[swap]` section replaces original routines with the C port in `engine/` (first:
  the road point walk 0x4169d0), or runs both and logs differences.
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
  4-car race (21,082 steps, to the finish) replays from the files plus the game's clock. The per-frame item
  routine (items option, 0x443fa0) is ported and equal to the original in the emulator
  on fuzzed states; the object pools it feeds are not ported yet.

Format notes: [docs/formats.md](docs/formats.md).

## No game data here

This repository contains only our own code and format documentation. You need
a legal copy of N.I.C.E. 2 (for example from GOG). Never commit extracted
assets or decompiled code.

## Quick start

```
python -m venv .venv
.venv\Scripts\pip install numpy pillow
.venv\Scripts\python tools\synunpack.py tree "<game folder>" <unpacked>
.venv\Scripts\python tools\track_export.py <unpacked> Austria austria1 <export>\austria1
.venv\Scripts\python tools\replay_export.py <unpacked> <export> <unpacked>\FahrKauf\CarRepla\mark5.rpy
.venv\Scripts\python tools\serve.py <export>
```

Then open http://127.0.0.1:5190/.

## Roadmap (draft)

Same approach as OpenRCT2 and re3: replace the original exe piece by piece
through DLL hooks, comparing each part against the original, so the game
stays playable the whole time. Arcade (`n2_arc`) comes before the simulation
(`n2_std`). After that: own renderer, SDL3 input and force feedback, own
audio, a fixed physics tick, and finally an exe of its own.

Ideas for later (not started):
- Own audio: optional extra tracks for the shuffle music, e.g. the N.I.C.E. 1
  soundtrack ("Have a N.I.C.E day! Soundtrack", available on Steam). The
  player points the game at their own copy; no music in this repository.

## License

opeNice2 is free software under the GNU General Public License v3.0 or later
(see [LICENSE](LICENSE)). This covers the code and documentation in this
repository only; N.I.C.E. 2 and its data remain the property of their owners.
