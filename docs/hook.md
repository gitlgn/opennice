# Phase 1: hook DLL (`hook/`)

`open2h.dll` runs inside the original `n2_arc.exe` (German GOG build 1.0.4;
all addresses below are for that exe). It is the base for replacing engine
parts one by one and comparing them with the original.

## Loading

The exe imports `DINPUT.dll` for one function, `DirectInputCreateA`. In a
**copy** of the game, rename that import to `OPEN2H.dll` (same length):

```
.venv\Scripts\python tools\patch_import.py <copy>\n2_arc.exe DINPUT.dll OPEN2H.dll
```

The DLL forwards `DirectInputCreateA` to the system `dinput.dll`. Build with
`hook\build.cmd` (Visual Studio 2022, x86), copy `hook\build\open2h.dll` and
`hook\open2h.ini.example` (as `open2h.ini`) next to the exe.

Every patch checks the call target it replaces and logs to `open2h.log`;
on a different exe it changes nothing.

## Test mode: unattended autopilot race

The engine contains a developer **record-lap mode** that the shipped game never
switches on: main (0x449da0) runs `0x44a0a0` instead of the front end when a car
code is set at 0x4d8318. That function copies track folder (0x4d82d0), level
(0x4d82f0, leading `r` = reversed) and car into the race settings, sets one
driver and 3 laps, and calls the race (0x423070, via the pointer at 0x4d4044).
The race setup (0x41e710) sees the flag at 0x4d8338 and gives the car to the
autopilot (player index 0x4ab8c0 = −1, the same state the in-game **A** key
toggles). After the race the time of the last lap goes to `rekord.txt`
(1/100 s) and the game exits.

`open2h` with `[test] Enable=1` replaces the call at 0x44a053 (a stub that
returns 1 before the front end) with its own function, which fills those
globals from `open2h.ini` and calls `0x44a0a0`. Two race options that the menu
normally sets would be 0 without it; the DLL sets them to 100 if they are 0
(0x4d3e5a scales grip: `_DAT_004ab848 = value × 0.01`; 0x4d3e58 was already
180 in the first run, so it is set elsewhere).

The physics call in the race loop (0x41ff9e → 0x431a80, `cdecl (float *car,
float dt)`) goes through a wrapper that runs the original and logs one CSV row
per car and step to `open2h_physics.csv`:
`t, car, dt, x, y, z, vx, vy, vz, speed, gear, rpm, wheel, throttle, flags`
(car state floats 0x2b–0x2d, 0x45–0x47, short at 0x88, floats 0x89, 0x69, 0x91,
dword 0x2a).

## First run (2026-12-06)

Austria 1, Samurai RT (`MARK5`), windowed: the game started, raced 3 laps on
its own and exited after 296 s; 9467 physics steps logged, `rekord.txt` = 7951.

Results from the log:

* The physics step runs once per rendered frame with a variable dt
  (0.016–0.040 s here, mean 0.031); there is no fixed tick.
* Velocity is in 1/10 world units per second (position change = 10 × v × dt).
  With world units ≈ decimetres, v is about m/s; the top speed seen was 66 m/s.
* rpm = v × gear ratio × 30.55 in every gear, which is exactly
  10 × 60 / (2π × wheel radius 3.125): the gearbox formula in
  [formats.md](formats.md#car-physics-values) is confirmed.
* The autopilot only used gears 1–4 and peaked at 11524 rpm (max rpm 11000:
  the limiter lets it overshoot a little).
* The low 4 bits of the state flags change on bumps and are 0xF on flat road:
  most likely ground contact per wheel. 0x40000 is set before the start.
* Lap times from the positions: 105.8, 95.7, 79.5 s; the last one matches
  `rekord.txt`. The autopilot gets faster every lap (it seems to learn the
  track; not traced).

## Next

Reimplement parts of 0x431a80 in the DLL, run them next to the original on
the same car state and log the difference. Candidates in order: engine rpm and
torque lookup, gear change, drag, then the tyre forces.
