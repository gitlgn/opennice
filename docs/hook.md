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

A test race also runs while its window is in the background or minimized
(`[test] Background=1`, the default). Unfocused, the game nearly stops: WM_ACTIVATEAPP
stores the focus state at 0x52afe4 (0x45531d), and while it is 0 the message loop parks
in WaitMessage (tests at 0x4493bb and 0x449484); minimized, the frame's flip (surface
vtable +0x2c, 0x40e48c) fails and is retried at 0x40e497 until it succeeds, each try
waiting in the DirectDraw wrapper. The hook turns both tests into jumps and lets the
flip be retried once only. Neither changes race state: run20 (recorded minimized)
seemed to differ before step 0 (car 0 +0x3e4 random rev limit, +0x4cc `(rand & 31) *
0.1` of the car set-up), but that was the replay's seed before the race (rewound 1280
draws, the game's count is 1270: the first frame's rain call respawns by the camera, see
"Replaying rain races"); from 1270 run20 replays steps 0 and 1. `[test] Weather=N` sets the race conditions (0 day, 1 night, 2 rain,
3 snow, 4 fog, 5 evening, 6 morning).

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

The window must fit the desktop: with a game resolution larger than the
desktop (3440×1440 on a 1024×768 desktop) dgVoodoo's DirectDraw crashes in a
surface `Lock` while the loading screen draws (0x423070 → 0x451ac0 →
0x451150). The test copy uses 800×600.

## Probes: recording engine state inside a function

`[probe] Addr1..4` arm hardware breakpoints (debug registers DR0–DR3, set
through a vectored exception handler) at up to four code addresses for the
car-0 physics steps `FromStep .. FromStep+Steps−1`. Each hit appends a record
to `open2h_probe.bin` (3084 bytes): probe address, step, car index, the CPU
registers, x87 control/status/tag words and the 8 x87 registers, 0x400 bytes of
stack from `esp`, and the car's 0x778-byte state. The physics wrapper adds a
record before (followed by the step's dt) and after each step. When the probes
are armed, the DLL also writes `open2h_globals.bin`, the memory 0x46b000–0x53f000
(the exe's data section with all engine globals). `ExitAfterStep` ends the
game after that many car-0 steps, so a recording run needs no interaction.

`[probe] Snapshot = 300,301,700,1100,1500` (up to 16 step numbers) also saves
all readable committed memory of the process before car 0's step N to
`open2h_mem_<N>.bin` (records: u32 base, u32 size, bytes; about 100 MB each).
The globals dump alone misses heap data such as the road and object tables,
the car meshes and the textures; with the snapshots the emulator can run a
whole physics step.

`tools/probe.py` reads the records. The vectored handler also logs access
violations with the game-code return addresses found on the stack, which is
how the crash above was traced.

## Checking a reimplementation

`tools/x86emu.py` is a small x86/x87 interpreter that runs the original machine
code of the exe on a recorded state: exe image, globals dump, recorded stack
and registers, car state. It implements only the instructions the physics code
uses and fails on any read of memory that was never loaded, so it lists the
inputs of a piece of code exactly. The game runs the x87 at 53-bit precision
(control word 0x27F), so Python floats with float32 rounding at every 32-bit
store give the same bits as the real FPU.

`tools/physics.py` is the reimplementation, `tools/physics_check.py` compares it
with a recording (probes at 0x431a80, 0x431e07, 0x432e88):

```
.venv\Scripts\python tools\physics_check.py open2h_probe.bin open2h_globals.bin
```

Run of 2026-12-06 (Austria 1, Samurai RT, car-0 steps 300–1799):

* emulator vs. game: section A and the sub-steps bit-identical (200/200 and
  300/300 checked);
* `physics.step_begin` (section A) 1500/1500 steps, `physics.substep`
  15000/15000 sub-steps bit-identical, including 6 up- and 6 downshifts, 577
  sub-steps with wheel spin and 160 with the driven wheels in the air;
* branches the race did not reach (braking, the 0x141/0x143/0x144 timers,
  engine damage with its random misfires, over-revving after a shift, the
  player car with automatic gears off) were checked with `tools/physics_fuzz.py`:
  perturbed recorded states run through both the emulator and `physics.substep`,
  6400 cases bit-identical; every loop instruction was executed except a second
  `clutch target > 1` clamp that no path can reach.

The rest of the step after the sub-steps (section C, 0x432e88–0x43851f:
ground and grip, contacts with road, objects and other cars, suspension,
body attitude from the wheels, skid marks, dust, wheel spin, odometers,
stuck reset, track items) is `physics.step_end`. `tools/step_check.py` runs it
against the original on the merged snapshots of a recording run
(snapshots + probes at 0x431a80, 0x431e07, 0x432e88):

```
.venv\Scripts\python tools\step_check.py n2_arc.exe <run dir> check
.venv\Scripts\python tools\step_check.py n2_arc.exe <run dir> fuzz --cases 400
```

`check` compares every recorded step at 10 checkpoints (car state, stack
temporaries, random seed, contact list, particles) and at the end. `fuzz`
changes the recorded input (car lowered into the ground, tilted, spinning,
fast, crashing down, a second car close by, an object, track items, the
stuck timer, track-section flags, visual damage on/off, force feedback, ...)
and compares the end state of all cars, the random seed, the odometer, the
contact list, particles, sparks, skid marks, items, hit globals and the car
meshes (dents).

Run of 2026-12-06 (same race, snapshots at steps 300/301/700/1100/1500):
`check` 1500/1500 steps bit-identical at every checkpoint. `fuzz`: every
case bit-identical except those where the original itself reads memory that
is not in the snapshots (skid-mark colour from a texture that was never
loaded, 0x411d83). Sounds, force-feedback effects and the camera shake
(0x452580.., 0x44bf30, 0x43b610) are not modelled; `Env.fx` is the hook for
them.

## Physics step 0x431a80, what is known

`void physics(float *car, float dt)`; the state is a float array (indices as
in `tools/physics.py`).

**Section A** (0x431a80–0x431e07): save position and orientation as the step's
start values, linear drag `v −= k·v·dt` with `k = s[0x94]·#GRIP[4]` (+2× per
flag 0x8000/0x10000, ×(1+3(s[0x149]−0.5)) above 0.5), the 6 contact points and
4 body corners to world space, decay of s[0xa0].

**Drivetrain**, 10 sub-steps of dt/10 (0x431e07–0x432e82):

1. Wheel rpm = gear ratio × driven-wheel speed s[0x69] / (radius × 0.1 × world
   scale) × 60.
2. Automatic gearbox (every car except the human player's, unless option bit
   0x100): a shift timer s[0x9f] (±1 after a shift) blocks the next shift.
   Down when `0.9 × ratio(g−1) × T(rpm in g−1) > ratio(g) × T(rpm)`, up when
   `ratio(g+1) × T(rpm in g+1) > ratio(g) × T(rpm)` with the clutch fully in
   and the driven wheels on the ground. T is the #MOTO torque table, one value
   per 1000 rpm, linear in between, capped at 14000 rpm.
3. Clutch s[0x91] moves at 6/s towards a target: 1 if the engine is not faster
   than the wheels, else `(rpm−1500)/3500 + (wheel rpm−700)/3700`; below 700 rpm
   the engine is held at 700 and the clutch opens.
4. Throttle: the autopilot's request s[0x8a] (at least `(1200−rpm)/2400`, 1 when
   braking). A shift above 3000 rpm while the clutch still slips cuts it.
5. Engine torque `T(rpm) × throttle − (1−throttle) × rpm / s[0x98]`, minus the
   limiter `s[0x97] × (rpm/max rpm − 1)` above max rpm (meaning of s[0x97],
   s[0x98] not yet mapped to the car file; 1050 and 53.76 for the Samurai).
6. Torque through the clutch: what would bring engine and wheels to the same
   rpm in this sub-step, capped at `s[0x97] × clutch` (×3 when braking). The
   rest changes the engine rpm.
7. Drive force = ratio × clutch torque / (radius × 0.1). Above the traction
   limit `s[0x6c] × s[0x96]` the car goes into wheel spin (flag 0x400): the wheel
   runs ahead and the car only gets a sliding force that falls with the slip
   speed. Otherwise the whole force / mass (s[0x5c]) accelerates the car along
   its forward axis and the wheel speed follows the car.

**Section C** (0x432e88–0x43851f), in order:

1. Ground and grip (at least one wheel down): the velocity change the tyres
   can deliver this step, limited by grip (#GRIP values, slip s[0x6a], tyre
   wear s[0x146]), split into a part kept and a sliding part; roll from the
   side force.
2. Contacts: nearest road point, road segment and lane, and the list of
   objects and cars within reach (0x4a3a88, 56 bytes each; another car is
   predicted one frame ahead with this car's own matrix and spin).
3. Body points: the 6 contact points against road, objects and cars (ray
   0x414c80). Push-out along the summed correction (the engine only looks at
   the first 5 points for its length), friction impulses per point (wheels 70 %
   of the normal part), 12 sparks per fast sliding hit, impulses through
   0x439a30 (damage share on hard hits, linear and angular part, force
   feedback peaks) and visual damage 0x427b80 (option 0x800000: dents in the
   two car meshes, recomputed normals 0x42da80, wheel camber knocks).
   Car-car hits (0x4391c0) exchange momentum along the relative velocity with
   80 % restitution and throw sparks.
4. Wheels: ray per wheel, surface type, bumps, items (pick-ups, hit counters).
5. Suspension: spring and damper per wheel along the car's up axis, landing
   wear s[0x14c]; body pitch and roll from the wheel forces; spring lengths.
6. Skid marks (ring of 128), dust particles from the ground texture colour,
   wheel spin angles.
7. Tail: odometers (double), stuck timer s[0xaf] (> 2 s: back onto the
   stored road point, 0x425a80), speed s[0x8e], acceleration, force feedback.

## Standalone

`tools/world.py` fills a memory image (exe sections + own heap) the way the
loaders do, from the game files only:

* level loader 0x42ec60: vertices, faces, road points (+ closing copy, lap length
  0x4af530), placed objects;
* the level text (`<level>.txt` in the track's `.SYN`, read at 0x4301f0): section
  `#TUNN`, one `from,to` pair per line, sets the road point word +0x66 = 1 on points
  from..to−1 (tunnels: the renderer tests it, and the driver AI does not overtake
  there); section `#TANK` the pit lane (edges across the road, six marks along the lap;
  all nine values equal the game's);
* 0x430f50: per road point the curve radius +0x44 the AI's speed plan reads;
* 0x430cc0: road point and lane of every vertex (0x4169d0, 0x4165e0), then per road
  point and lane (0..4) the list of faces in the point's draw range whose vertices
  span that point and lane (faces textured `CAUSTIC` are left out);
* surface table 0x4d4050 from `TXExtra.txt` (0x430071, the engine's own float parser
  0x42ea30);
* 8-bit textures and RGB555 palettes for the texel lookup 0x411c30 (`REIFEN` from `Div`);
* OIF meshes 0x42cfe0: radius, max x, quads split by the planarity test 0x42cce0,
  polygons over 4 corners fanned into quads/triangles, `TXPG` names to texture handles,
  normals 0x42da80.

* after the track's objects (0x42fa70..0x42ffc9): the sky ball from the track and the
  effect / item meshes from `Div` (car shadow, oil and nail patches, shot, rocket, mine,
  grenade, `Brutz`, flame, digits 1-8, `bcoll`), each type index kept in a global; the
  cars' meshes follow (type 39 on Austria 1);
* car types 0x42dd70 from `Autos\<car>\<car>.txt` (folders in `Autos\*.*` order);
  all 47 type records byte-equal to the game's.

Compared with the snapshots of the recording run: every byte the step reads is equal,
except pointers and unused padding. The whole road table (1060 points) equals the
game's, the lane-list pointers aside.

`tools/sim.py` adds the race set-up globals (gravity and roll factor, options, player,
driver records, random seed; `Setup`) and runs `physics.step` per frame:

```
.venv\Scripts\python tools\sim.py check n2_arc.exe <game dir> <run dir>
.venv\Scripts\python tools\sim.py run n2_arc.exe <game dir> <run dir> out.csv --steps 600 --dt 0.0333 [--hold]
```

`tools/cars.py` builds a car's start record like the race start (0x424c50): car type
from the driver's car name, 9 random values, the meshes (body `%<car>` hidt or norm by
option bit 0x20 with the paint texture `TEXT[driver +0xc]` in place of the texture named
like the car, body ldt1/ldt2, `colli`, the tyre mesh in hidt/norm/ldt1), the tuning
fields (driver +0x4a..+0x5c and +0x62.. through the factor table 0x46d8d0), the
constants of 0x4253c0 (body box from the mesh, wheel, camera, gearbox, engine curve,
grip) and the grid place 0x425a80 on road point count − 4. Checked against the original:
`0x424c50` run in the emulator on the same memory gives the same 0x778 bytes, seed,
mesh types and driver record for every tried variant (options hidt/norm and REFU bit,
camera and game modes, bump option, other car, unknown car name, driver tunings). The
meshes match the game's except the vertex light (set at render time), texture handles
(the game has registered more textures by then), padding and unused corner slots.
Compared with a real race start (run5, recorded from step 0) through the emulated
session start, see below.

`check` starts from the car record of the first recorded step, feeds in the fields the
race logic and the driver AI write between two steps (`sim.INPUTS`, from the
recording) and compares every step's result: 1500/1500 steps bit-identical in a
chained run (each step starts from the simulator's own previous result), about 3 ms
per step. The set-up values and the start record still come from the recording;
`n2_arc.exe` is only read for its static data sections. `run` writes a trajectory
(CSV) with fixed frame times, the AI inputs replayed or held. `start` needs no
recording: it builds the race from the files (default set-up, one driver) and runs it;
the car falls from its grid place onto the road and comes to rest. `start` has no
driver yet (the AI needs the race set-up and the session start, see below).

`tools/race.py` is the race logic and driver AI between two steps (frame order of the
race function 0x41e710 from 0x41fac0): after every car's step the road point 0x4169d0,
the offset across the road 0x4167f0, laps and timers 0x426ee0, ranking and catch-up
0x427520 and the pit logic 0x4290f0; at the start of the next frame slipstream
0x43a060, road extents 0x428ee0, the mode-4 rivalry, then per car the driver AI
0x429570 (speed plan 0x42ba30, brake distance 0x429490, pit lane states, traffic,
overtaking, lane choice, steering, pedals). Each routine was compared with the
original run in the emulator on fuzzed engine states (every written byte, 3000-7000
trials each, multi-car for the AI with all pit states and overtaking; a deliberately
broken port is caught). `drive` runs the recorded race in a closed loop: the inputs
are no longer fed in, race.py computes them, and every frame's whole car record is
compared with the recording: 1499/1499 frames bit-identical, about 3 ms per frame, on
both recordings (run5 starts at the race's first physics step, so it covers the start
countdown and the start). The countdown / finish clock (0x422bd9, 0x422d0e) and the
item power timers (0x41f9e7: +0x98 timer, +0x90 factor, constants recomputed on change)
were also compared with the original code ranges on 1500 fuzzed states.

`race.session_start` is the session set-up before the first frame (0x41e710..0x41edc1,
offline game): clocks and counters, the pit-stop limit (laps + 0.5 minus a random
0..0.24 laps), the start countdown (-4.99 s), the grid (cars ordered by the driver's
grid position, two rows from road point 0 at ±25 across, each row moving back by the
car's length + 15; mirrored layout when 0x4b2dcc is set), the item slots 0x444b80, player
and camera car, the CD track pick (random tracks draw from the race generator), the road
offsets and the start message. Compared with the original run in the emulator on the
same file-built memory: every word of the game's globals and car records equal, for 1-8
cars, both grid orders, both layouts, with and without random music.

`from-start` chains all of it for a recording that starts at step 0 (run5): car set-up,
session start, a first frame with dt = 0 (the original skips the physics step when dt
is 0), then the recorded frame times: 1500/1500 steps bit-identical, with only the menu's
options block, the driver records, the frame times and the seed before the race taken
from the recording. With `--menu` the race globals come from the options block alone
through `race.race_setup` (0x423080 up to the level load: mirror, reversed, race conditions,
mode, laps, time limit, grip / gravity / roll percent, the mode cases); every word of
.data / .bss after the session start is then equal to the build from the recorded
globals, and the 1500 steps stay identical. `race_setup` itself was compared with the
original routine in the emulator on 3000 random options blocks (all modes, 0-10
drivers, NaN / zero time limits): no differing word.
The seed is the step-0 seed rewound by 12 draws (9 car set-up, 1 pit-stop limit, 1 CD
track, 1 the AI's start rev target).

```
.venv\Scripts\python tools\sim.py from-start n2_arc.exe <game dir> <run dir>
```

How the frame loop was split into logic and presentation: the original session start
and frame loop run in the emulator on memory built from the files, with rendering,
texture upload, sound, music, keyboard / joystick polling and the screen flip skipped,
and every memory write is attributed to the routine it comes from. Besides the routines
above, a frame only writes camera / render / timing state and the HUD's 0-100 stopwatch
(0x4203a7). Running the original session start this way on the file-built memory gives
car 0's record before step 0 equal to the game's, except the four sound channel handles
(+0x71c..+0x72c, device-dependent), once the seed before the race is known (it is
rewound from the recorded one: 9 draws in the car set-up, 2 in the session start, 1 for
the CD music track).

```
.venv\Scripts\python tools\sim.py drive n2_arc.exe <game dir> <run dir>
```

Not ported yet: the loop's keys, replay,
network (including the second physics step 0x438700, see below), HUD, the player's
controls 0x428340 and the sound engine. The items (option 0x40) are ported since:
see "Items" below.

Wrecked cars (flag 0x20000, `race.wreck_smoke`, 0x41fc89..0x41ff33): instead of a
driver the car gets throttle +0x228 = 0, brake +0x22c = 0.5 and +0x2b8 = 0, and its smoke
timer +0x574 runs down by dt; each time it drops below 0 it goes up by 0.1 s and one
smoke particle starts at a random point of the car's box (5 random numbers plus
spawn_particle's 2). Fuzzed against the original (driver loop 0x41fbe5..0x41ff59 with
up to 6 cars, wrecked or not, random timers, boxes, poses and particle pools; replay
recorder calls compared as a log): 0 mismatches.

The second physics step 0x438700 (car flag 0x80000) is network only: it moves a car
from the last three state packets received for it (tables 0x4d8898 / 0x4d9298 /
0x4d9a88, 128 bytes per car, filled only at 0x44bc0d.. from the buffer 0x4da4c8 that
0x44b876 fills through DirectPlay's Receive, DPLAYX ordinal 1 = DirectPlayCreate). The
only place that sets 0x80000 is the outgoing state packet (0x4385ed: car flags | 0x80000
at packet +0x14), so a car carries it only on the receiving side. Offline it cannot
occur; `sim` still raises if it does. A modern port replaces it with its own network
code rather than porting it.

Items (options word bit 0x40, off in all recordings so far: 0x32fbbd). With it on,
0x44a1d0 gives each driver 22 item slots of 8 bytes at driver +0x96 (i16 state: -1
empty, 0 ready, 1 in use, -2 used up, -3 none left; i16 count from the table 0x46e358;
i16 uses, >= 100 ends it; i16 kind), 8 of them with kinds 1..7. The frame's tail
(0x421990..0x4219cc, after the ranking, before the pit stops; `race.frame_tail` in
`after_physics`) runs the item routine 0x443fa0 (`race.item_frame`), then moves a row of
object pools, then the player's target lock 0x447d00 (`race.target_lock`). Per car with
items (+0x3dc > 0, not flag 0x80000) the slots in use do: 0 and 3 an effect object every
1/6 s from 8 units ahead (0x447050, `race.effect_spawn`; kind 1 scatters the direction
with 3 random draws), 4 for 5 s a box test against the other cars within 100 units that
sets their flag 0x10000 (hit from ahead) or 0x8000 and ends the item, 9 after 7 s clears
the car's flags 0x18000, 10 a 5 s timer, 11 for 5 s velocity += forward * dt * -19.62. A
slot not in use with no count left becomes -3, and its sound channel is released.
`race.item_use` is 0x443ef0 (firing stops slot 0 or 3). Sound (0x452580..0x452b70) and
replay events (0x43b610, 0x43b6b0) go to an `fx(name, *args)` hook; network calls raise.
Compared with the original in the emulator (sound / replay calls stubbed and logged) on
12,600 fuzzed states (1,500 hits, 4,000 effect spawns): memory and the logged calls
equal; the first draft walked the four box corners in the wrong order, which only the
logged hit position showed. Broken
variants (no hits, a changed scatter draw, no item use, other refill counts, another
crosshair) are caught.

The same tail first ages the dust / smoke particles (0x411460, `race.dust_frame`) and
the sparks (0x411020, `race.spark_frame`) that the physics step spawns. They belong to
the race state: `physics.spawn_particle` draws 2 random numbers per particle, but only
while the 256-slot pool has room, so without freeing dead particles a long race would
fill the pool, stop those draws and drift from the game (in a 3-lap 4-car race the dust
pool peaks at 154). Both compared with the original on 2,200 fuzzed pools: equal.
The other pools are not ported: effect objects 0x4c47f0 (0x447210), track objects
0x4c42a4 (0x4461e0), 0x4c3194 (0x444ef0), 0x4c42a8 (0x4454d0), track items 0x4c47f4
(0x413240), 0x49930c (0x413620), 0x4a3a80 (0x413840), 0x49ca8c (0x413350), and 0x412a70
with the setting 0x485724; `frame_tail` raises when one is in use (none is in the
recordings), so a race where item slot 0 or 3 fires stops there. The lock-on search of
0x447d00 (crosshair kinds 2 / 3 with 2+ cars) raises too. (All ported since: see
"Items" and "Frame tail" below.)

Several cars: `[test] Cars=MARK6,LEMAN,PANTH` in `open2h.ini` adds AI drivers 1.. to the
record-lap race (the hook writes their car codes and patches the mode's driver count,
the immediate at 0x44a0ba). The rest of each driver record stays as WinMain set it
(`cars.startup_drivers`, 0x449e04..0x449e5e and 0x44a022; byte-equal to both recordings'
8 driver records apart from car codes and the user name): 0x4c5b10..0x4d4048 cleared,
22 empty item slots per driver (+0x96 state and +0x9c kind = -1), display names from the
table at 0x46e428, driver 0's display name = the Windows user name (GetUserNameA), grid
position +0x92 = driver + 1, and in the options block grip 100 % and the lap-record
threshold 120.0 s. The registry key read next (0x44a620) then sets options word, laps,
grip, gravity and roll (the user's settings). A career save `Arcade\AutoSave.d8a`
(0x404ec0, read by the front end) would replace the driver records. Zeroed slots are not "empty":
the per-frame item routine 0x443fa0 (render part of the frame, 0x42199a) turns a slot
with state >= 0 and count <= 0 into -3. The hook counts steps after car 0's call, so
cars 1.. of frame k carry step k + 1 in the probe file; `from-start` lines them up.

run6 (4 cars, MARK5 / MARK6 / LEMAN / PANTH, Austria1, 3000 frames ≈ 51 s, start,
first lap, car-to-car contact): `from-start --menu` gives 2999/2999 frames with every
car's record bit-identical before each of its steps. The seed before the race is not
searched: the build counts its own draws and rewinds the step-0 seed by that many (a
fixed point, since the music pick's draw count depends on the values): run5 12 = car
set-up 9 + session start 2 (pit-stop limit, music) + first frame 1 (AI start rev); run6
42 = 36 + 2 + 4. The car loop and the music poll were also compared with the original
code in the emulator on 3000 fuzzed states each (no difference; a broken port variant
is caught in 263 resp. 34 of 300). Two things only several cars or a
different music pick showed:

* The frame's car loop (0x41ff3f) clears the car-contact flag 0x4000 after each car's
  driver; physics sets it on both cars of a contact.
* CD music: the frame end polls the track (0x454c90 at 0x422d07). Once `GetTickCount`
  is past the track's end (pick time + length from the CD's track table 0x52adc0 - 0.5
  s) the next random track is picked, which draws from the race generator. On the test
  machine track 4 has length 0, so a race that starts with track 4 re-picks in its
  first frames. The wall clock is not recorded and the frame times are smoothed (1.0,
  47.5, 55.25 ms, ...), so `from-start` uses the summed frame times before each poll as
  the clock; a race longer than a track would need the real clock in the recording.
  The hook option `[probe] Clock=1` logs it: the exe's GetTickCount import (0x468108)
  is wrapped and every call from the exe writes step, return address and value to
  `open2h_clock.bin` (the poll returns to 0x454cb8, the pick to 0x454c32). With that
  file `from-start` feeds the music code the game's values in order, only where the
  game reads the clock (`now` may be a function in `race.music_poll` / `music_track`),
  and stops when the order differs. Checked on run6 with a log built from the summed
  frame times (400/400 frames; a forced extra re-pick is caught).

run7 (4 cars as run6, `ExitAfterStep=0`, `Clock=1`: the whole race, 21,082 physics
steps / 351.6 s, step records for the first 9,000) showed three things:

* The first frame (dt = 0) has no music poll at its start: there is no frame before it
  to end. The poll at its end (clock read labelled step 0) comes before step 0, so its
  draws count to the seed rewind (run7: 36 + 2 + 4 + 1, the re-pick of a 0-length
  track). The build polled once too often; the summed-dt clock hid that.
* Frame times come from the same clock (0x422109..0x42234d, offline): ms = the frame's
  GetTickCount - the previous frame's (0 -> 1, at most 100), dt = ms / 1000 while dt is
  0 (the first frame after the session start, whose music pick time is the first
  'previous'), else dt = (dt + ms / 1000) / 2, stored f32. All 9,000 recorded dts are
  equal. So `from-start --to-end` goes on past the step records with the frame times
  from the clock log (`sim.frame_times`) and compares every car's position after each
  step with the hook's physics CSV (3 decimals) until the session ends.
* The CRT's acos (0x45c894, used for the AI's wanted steering angle +0x400) returns the
  `fpatan` result in the x87 register: precision control (53 bits) does not apply to
  fpatan, so the value keeps a 64-bit mantissa, and the following
  `1.570796326795 - acos` rounds once to 53 bits. Rounding acos to a double first gave
  one f32 bit off at step 2397 (h = 7.3e-10, where the subtraction cancels almost all
  digits). `race._acos` now computes fpatan to 64 bits with `decimal`. The emulator
  models x87 registers as doubles, so its fuzzing cannot see this; fsin / fcos (used in
  `physics.rot_euler` and a few more places) behave the same way and are the first
  suspects for any later 1-bit difference.

With these, `from-start --menu --to-end` on run7: 8999/8999 steps bit-identical for
all four cars (whole car records), then steps 8999..21081 to the end of the log with
every car's position equal to the game's physics log, frame times from the clock log
alone. The race's second CD track ends mid-race (re-pick at step 13308) and replays
from the logged clock. Finish: LEMAN, MARK6, MARK5, PANTH (best laps 78.02, 78.80,
93.02, 96.78 s).

```
.venv\Scripts\python tools\sim.py from-start n2_arc.exe <game dir> <run dir> --menu --to-end
```

`start` runs a whole race from the game files alone, every car driven by the AI
(record-lap flag on, no human player): an options block (track, level, laps, grip,
gravity, roll; options word 0, so no CD music, record threshold 120 s) → `race_setup` →
level load → car set-up (one driver per car name, game defaults as above) → session
start → frames of fixed dt until the session ends 10 s after the finish. One CSV row
per car and frame (position, speed, lap, race position, race distance, last lap time).
Austria / austria1, 3 laps, dt 1/30: MARK5, MARK6, LEMAN, PANTH finish LEMAN, MARK6,
MARK5, PANTH (best laps 69.1-87.3 s). Its frames are the code checked above; the whole
race to the finish has no recording to compare with.

```
.venv\Scripts\python tools\sim.py start n2_arc.exe <game dir> out.csv --car MARK5,LEMAN --steps 9000
```

## C port and swap (`engine/`)

The game is 32-bit and the Python port runs in a 64-bit Python, so the routines
that replace the original inside the running game are ported once more, to C
(`engine/*.c`). The same sources build twice:

* into `open2h.dll` (32-bit, `hook\build.cmd`), where an engine address is a pointer;
* into `engine\build\n2test.dll` (64-bit, `engine\build_test.cmd`, `N2_TEST`), where
  addresses go through a page table that `tools/cport.py` fills on demand from a
  `physics.Mem` and writes back after the call. Each C routine is compared with the
  Python port and with the original in x86emu on the same states.

Floating point follows the Python port: float fields are read as double, arithmetic
is double (SSE2 in both builds, `/fp:precise`, no contraction), `F()` rounds to float
like a store. The 32-bit object was checked to use SSE2 (`mulsd`/`addsd`/`cvtsd2ss`)
and not x87 arithmetic.

`[swap]` in `open2h.ini` (independent of `[test] Enable`): `RoadSegment=1` jumps from
the entry of 0x4169d0 to the C port; `RoadSegment=2` is shadow mode, where both run,
the original's result is used and every difference is logged (the first 20, and a
count at exit, with MXCSR). The entry hook checks the 9 bytes it moves to a trampoline.

So far: road_segment (0x4169d0, the road point walk used by physics, race logic and
AI). `cport.py fuzz`: 20,000 random points and start indices (spread 1..3000 around
road points, 2 % NaN): C port, Python port and original agree in all cases; a 0.1 %
shift in z is caught.

In the game (4 cars, Austria, 3 laps): shadow mode (run8) compared 1,763,462 calls
over the whole race, 0 differ; MXCSR stayed 0x1f80 in its control bits (only sticky
exception flags set). With `RoadSegment=1` (run9) the race ran on the C port to the
end and `sim.py from-start --menu --to-end` replays it from the files: 8999/8999 steps
bit-identical, then positions equal to the physics log up to the finish (18,067 steps).

```
engine\build_test.cmd
.venv\Scripts\python tools\cport.py n2_arc.exe <run dir> fuzz --cases 20000
```

### Physics step in C

The whole physics step 0x431a80 with its call tree is ported to C (`engine/phys_step.c`:
step begin, drivetrain sub-steps, ground; `phys_contact.c`: terrain and object
contacts, body points, car-car hits, damage and dents, sparks; `phys_wheel.c`: wheels,
suspension, track items, skid marks, dust, wheel spin, step tail; `phys_fx.c`: effects).
Checks without the game:

* `sim.py --c ...` runs every replay with the C step instead of the Python one: run7,
  run8 and run9 from the menu to the finish, run6 and run5 all bit-identical.
* `cport.py step`: C vs Python step on recorded states changed like step_check fuzz,
  random dt, all memory compared: 558/558 equal; dt x 1.0001 is caught in 10/10.
* `step_check.py fuzz --port c`: C step end vs the original in x86emu: 578/600 OK, the
  rest read texture memory the snapshots lack (both sides).

Effects (no physics state) are the calls the original makes at the same point with the
same arguments, each through `n2_fx(fn, n, args)`: impact and car-hit sounds
(0x452580 voice, 0x452b70 position, 0x4527b0 range, 0x452800 volume), item sounds
(0x452540, pan 0x452890: +0.8 for odd wheels), replay events 0x43b610, skid quads
(network 0x44cd60, replay 0x43b820), particles to the replay 0x43b8d0, network
messages 0x44bf30 / 0x44c0b0, force feedback 0x448c90 (mode 0x4d8168 = 1: `x +- |y|, 0`).
0x448070 is the option-bit test of 0x4d3e3c (pure, ported). The hook calls the game's
functions; the test build logs them. `cport.py fxcheck` runs the original step end in
x86emu with those 13 functions stubbed to log their arguments and compares the log
with the C port's: 919/919 cases equal (camera car, force feedback mode and the voice
return varied), every function reached.

sin/cos: the 32-bit ucrt differs from the 64-bit ucrt (which the Python port and
x86emu use) in the last bit for about 13 % of inputs (0 differences after rounding to
float in 3.2 million inputs, but the step adds sin values before rounding). In the
hook build the C step therefore calls the game's own sin/cos (0x45c6f4 / 0x45c644)
like the original (`n2_sin`/`n2_cos` in `engine/n2mem.h`). Also `fmod` (0x45c3c0):
exact either way, but the game's fmod leaves its result in a CRT scratch double at
0x53d3b0; a first shadow start (248 steps) showed that block as the only difference
(all car states and other memory equal), so the C step now calls the game's fmod too.

Shadow race in the game (run10, 4 cars, Austria, 3 laps, `RoadSegment=0`,
`Physics=2`): 79,208 steps. 9,711 of them had differing blocks, all of them written
only by effects that are muted in the C half: sound voices (0x4e5040..0x4e5640, the
voice table at 0x4e4e08), the replay recorder (counter 0x4b334c, write pointer
0x4c146c, skid recorder 0x43b820: 0x4bbd98 and 0x4c01d4). No block of the car states,
particles, sparks, skid ring, items or meshes differed. `sim.py --c` replays run10 to
the finish (8999/8999 steps, then positions equal to the physics log).

Race on the C step (run11, `Physics=1`, `RoadSegment=0`, same setup): the whole
race ran on `n2_physics_step` with the game's sound, force feedback and replay
calls from `phys_fx.c` (21,036 steps, 350.9 s, no errors). The original's entry
probe never fires then, so `physics_check.groups` takes the hook's BEFORE record
as the step entry (equal to the entry probe in step, car and state in all 35,997
steps of run10). `sim.py from-start --menu --to-end` replays run11 with the Python
port: 8999/8999 steps bit-identical, then positions equal to the physics log to the
finish (21,035 steps); with `--c` too.

`[swap] Physics=1` runs `n2_physics_step` instead of 0x431a80 (call at 0x41ff9e, its
only caller; with `[test] Enable=1` through the test hook). `Physics=2` is shadow mode:
the C step runs first with effects muted, its result is kept, .data
(0x46b000..0x53e914) and the vertex/polygon arrays of the cars' meshes are put back
and the original runs, so the game goes on with the original; differing 64-byte blocks
are counted per address and listed at exit (blocks that only effects write, like
sound voices or the replay buffer, show up there by address).

```
.venv\Scripts\python tools\cport.py n2_arc.exe <run dir> step --cases 300
.venv\Scripts\python tools\cport.py n2_arc.exe <run dir> fxcheck --cases 300
.venv\Scripts\python tools\sim.py --c from-start n2_arc.exe <game dir> <run dir> --menu --to-end
```

### Race logic and driver AI in C

`engine/race_ai.c` ports `tools/race.py`: the six routines the race loop calls
between the physics steps, each with the original's signature (`engine/race.h`):
driver AI 0x429570 (speed plan, gaps, pit lane, hunting, overtaking, traffic,
lane and steering, pedals, the start), lap update 0x426ee0, ranking 0x427520,
pit stop 0x4290f0, slipstream 0x43a060, road extents 0x428ee0, plus road_offset
0x4167f0. The original also calls, without physics state: the item fire routine
0x442b50 (car index, +0x3da set to 9 around it: the repair) and the computer drivers' item use
0x42c0f0 (always, it checks the items option itself); both go through `n2_fx`.
The replay lap call 0x43bf40 and the network send 0x44c910 only happen in replays
and network races, where the hook keeps the originals.

pi/2 - acos: at 0x42b344 / 0x42b3c0 the CRT acos 0x45c894 leaves its result on the
x87 stack and `fsubr qword [0x468c48]` subtracts it from 1.570796326795.
`n2_acos_sub` does the same in the hook (the game's acos, the same fsubr); the test
build calls back into race.py's exact version.

Checks without the game:

* `sim.py --c ...` (C physics + C race + AI): run7, run8, run9, run10, run11 from
  the menu to the finish (8999/8999 steps, then positions equal to the physics log),
  run5 from-start 1500/1500 and drive 1499/1499 frames. Negative control: a bit
  flipped in the AI's steering after its 500th call is caught (121/400).
* `cport.py racecheck`: during a replay, before about 5 % of the calls of each routine
  the state is copied, the car and race globals changed at random (damage, wear,
  pit state, lane, overtake target, finished, start, airborne, slow, timers, mode 4,
  catch-up, mood, lap jump), and the original (x86emu, effects stubbed to log their
  arguments) and the C port run on copies; all written memory and the effect calls
  are compared. run6 1500 steps: 1129 checks, run7 2500 steps: 1857, run10 2500
  steps: 1905; 0 differ, none skipped. Negative control: one bit of +0x400 flipped
  after the C driver AI: 60/60 of its checks differ.

`[swap] Race=1` patches the six call sites (0x41fc7c AI, 0x420182 lap, 0x42019a
ranking, 0x4219eb pit, 0x41face slipstream, 0x41fad3 extents) to the C routines;
in network races (0x4c5b00) and replays (0x4ba188) the originals run. `Race=2` is
shadow mode like `Physics=2` (.data only), with a block list per routine at exit.

```
.venv\Scripts\python tools\cport.py n2_arc.exe <game dir> <run dir> racecheck --steps 2500 --p 0.05 --seed 1
```

Shadow race in the game (run12, 4 cars, Austria, 3 laps, `Physics=1`, `Race=2`):
21,791 steps; driver AI, lap update and pit stop 87,168 calls each, ranking,
slipstream and road extents 21,792 each, 0 differ (item fire and AI item use, muted
in the C half, left no differing block either; items were off). `sim.py --c` replays run12 to the finish.

Race on C physics + C race logic + AI (run13, `Physics=1`, `Race=1`, same setup):
22,211 steps, 370.5 s, no errors. `sim.py from-start --menu --to-end` replays it
bit-identically (8999/8999 steps, then positions equal to the physics log to the
finish), with the Python port and with `--c`.

## Items (Python port)

With the items option 0x40 every driver has 22 item slots (driver record 0x4c5bc2 +
372 * driver + 8 * slot: i16 state -1 empty / 0 ready / 1 in use, i16 count, ...). The
front end hands them out (0x44a1d0) to the player only; the hook's `[test] Items=1`
calls it for every driver of the test race (`Options=0x40` sets the option), keeping
the driver bytes +0x62..+0x79 that the call clears.

`tools/race.py`: the computer drivers' item use 0x42c0f0 (`ai_items`: choice of slot and
target, the shots), the hand-out `give_items`, the item fire routine 0x442b50
(`item_fire`, one case per slot: timed powers, target powers, the kick, the recall,
and the pool items below), the item timers 0x443fa0 (`item_frame`). The object pools,
each with its spawn and its per-frame routine, all called by `frame_tail` in the
original's order (0x421990..0x4219cc):

| module | pool (records, count) | spawn | frame |
| --- | --- | --- | --- |
| `items_proj` | 0x4c3998 (32 x 0x48, 0x4c47f4): slots 1/2 dropped on the road | in `proj_fire` | 0x413240 |
| `items_fxobj` | 0x4c47f8 (32 x 0x48, 0x4c47f0): effect objects | `race.effect_spawn` 0x447050 | 0x447210 |
| `items_pickups` | 0x4c42b0 (16 x 0x54, 0x4c42a4): slots 6/7 fired shells | 0x446060 | 0x4461e0 |
| `items_fxpool` | 0x49c788 (32 x 0x18, 0x49930c): explosions | 0x4134e0 | 0x413620 |
| `items_pool5` | 0x4c3198 (32 x 0x40, 0x4c3194): slot 5 mines | 0x444c30 | 0x444ef0 |
| `items_pool8` | 0x4c50f8 (32 x 0x50, 0x4c42a8): slot 8 shots | 0x445300 | 0x4454d0 |
| `items_fxpool` | 0x49ca90 (8 x 0x38, 0x4a3a80): spinning effects | 0x413690 | 0x413840 |
| `items_fxpool` | 0x49c710 (6 x 0x14, 0x49ca8c): markers | 0x4133c0 | 0x413350 |

`items_fxpool.mesh_ray` (0x415c50, segment against an object's mesh) is shared. The
network branches raise. The physics step's track-item test (0x4382c1, `physics._items`)
was ported before; it first ran in run16.

Checks without the game (x86emu, `emuh.dual`, presentation calls stubbed and their
arguments compared): every routine on fuzzed states, 0 differing bytes, each with a
deliberately broken copy that is caught: `item_fire` all 22 slots 2000 trials, the
pool slots 1/2/5/6/7/8 another 2700; `ai_items`, `give_items`; projectiles 2000,
pickups 2000, mines 2000, pool 8 1000 (+2040), effect objects 2000,
explosions/spinning/markers 2000. The shared helpers were merged afterwards; the fuzz
was repeated on the merged modules (all but pickups and effect objects so far) and
run16 below runs all of them.

Two things the replay was missing, found with items on:

* The world unload 0x431460 runs before every level load and marks all these pools
  free (kind -1). The build starts from the exe image (kind 0 = in use), so every
  spawn found no free record; `race.world_reset` (its race-state part) now runs when
  the world is built. Without it the spinning effects of a target hit did not draw
  their random numbers and the seed drifted (run15 step 529).
* The draw count before step 0 can settle on a wrong value: run16 settles on 42 and
  on 43 (the first frame's poll re-picked the music), both ending on the step-0 seed.
  The ambient sound log (below) has the game's seed at the first frame's end; the build
  must match it.

The track's ambient sounds 0x442130 (once a frame after the drawing, argument the
camera's road point) can draw from the race's random generator in some zones; the
camera is presentation and is not replayed. With `Clock=1` the hook wraps that call
(0x422cff) and adds three records to `open2h_clock.bin`: 0x80442130 camera road point,
0x80442131 seed before, 0x80442132 seed after. `from-start` checks its seed against
the game's at every frame's end and applies the call's draws (`sim.Ambient`). On
Austria no call drew (run16: 14,374 calls).

A per-call check for the replay (scratch tool, not in the repo): every call of the
race and item routines and of the physics step is run by the original on the
replay's state too and all written memory compared.

run16 (items race: 4 cars, Austria, 3 laps, `Options=0x40`, `Items=1`, `Physics=0`,
`Race=0`, `Clock=1`, 14,373 steps, 454 s): `from-start --menu --to-end` replays it
bit-identically: 8999/8999 steps with every field, then positions equal to the physics
log to the finish, the seed equal to the game's at all 14,373 frame ends. run15 (same
set-up, recorded before the seed log) now matches to step 1542; there car 1's +0x400
differs in the last bits while every routine and physics call around it matches the
original on the replay's state: an input differs that the old recording cannot show.

## Items in C (`engine/items_*.c`)

| file | routines |
| --- | --- |
| `items_ai.c` | `n2_ai_items` 0x42c0f0, `n2_give_items` 0x44a1d0, `n2_item_frame` 0x443fa0, `n2_item_use` 0x443ef0, `n2_effect_spawn` 0x447050 |
| `items_fire.c` | `n2_item_fire` 0x442b50, `n2_fxobj_frame` 0x447210 |
| `items_fx.c` | `n2_spawn_fx` 0x413690, `n2_fx_frame` 0x413840, `n2_spawn_mark` 0x4133c0, `n2_mark_frame` 0x413350, `n2_spawn_boom` 0x4134e0, `n2_boom_frame` 0x413620, `n2_mesh_ray` 0x415c50 |
| `items_proj.c` | `n2_proj_fire` (slots 1/2 of 0x442b50), `n2_proj_frame` 0x413240, `n2_pool5_spawn` 0x444c30, `n2_pool5_frame` 0x444ef0 |
| `items_pick.c` | `n2_pickup_spawn` 0x446060, `n2_pickup_frame` 0x4461e0, `n2_pickup_steer` 0x446c50, `n2_pool8_spawn` 0x445300, `n2_pool8_frame` 0x4454d0, `n2_pool8_move` 0x445ee0 |

All with the original's cdecl signatures. The impulse and damage of a hit
(`n2_car_impulse` 0x439a30, `n2_car_damage` 0x427b80) and `n2_orthonormalize`
0x4145e0 are shared with the physics step. Sound and replay
calls and the network calls (0x44bf30 object, 0x44c910 / 0x44c060 / 0x44c410 /
0x44bfb0 messages, only when 0x4c5b00 is set) go through `n2_fx` with the original's
arguments; the HUD message is the two memory writes of 0x422f20. In the test build
the network message words are logged as pseudo calls (0xfffff001.., 0xfffff010..)
and local arrays whose address the code passes on live at 0x7eff8000..0x7f000000
(`cport.SCRATCH_LO`). Where the Python port differed from the original (NaN timers
in the slot 9 and target-timer tests, two network message words) the C code follows
the original.

Checks without the game (x86emu, original vs C on fuzzed states, all written memory
and the presentation/network call logs compared): every routine at least 2000 trials
(item fire 9000+, slots 1/2 with the real projectile code 2500, effect objects 2500),
network mode included, 0 differ; each with deliberately broken copies, all caught.

`tools/cport.py`: `CPort.patch_items(R)` runs race.py's item routines and the pool
frame routines of the item modules in C; `n2t_items_c(1)` makes the C race code call
the C items in place (0x44bf30 returns 0 as offline). `sim.py --c` uses it.

`[swap] Items=1` patches the call sites outside the item code: the frame tail
0x42199a..0x4219c2 (item timers, the seven pool frames), item use 0x443ef0 (0x41f182,
0x428b73, 0x428e21, 0x428e95), item fire 0x442b50 (0x428b53 controls, 0x429914 driver
AI) and the computer drivers' item use 0x42c0f0 (0x42ae81); with `Race=1` the C race
code's calls of 0x42c0f0 / 0x442b50 go to the C items through `n2_fx`. Network races
and replays keep the originals. `Items=2` is shadow mode (.data and the cars' meshes).

* `sim.py --c` replays run16 (items race of the Python port) bit-identically: 8999/8999
  steps, positions equal to the physics log to the finish (14,373 steps). run13
  (items off) still to the finish.
* Shadow race run17 (`Items=2`, physics and race original, 4 cars, Austria, 3 laps,
  11,663 frames): effect objects, explosions, spinning effects, markers 0 differ;
  item timers 634 of 11,663 calls, projectiles 13, track objects 179, mines 12, pool 8
  76, item fire 3 of 3, AI item use 52 of 46,060. Their blocks are only what the muted
  calls leave different: the sound voices (0x4e5000..0x4e5600), the replay recorder
  (0x4b3340, 0x4c1440, 0x4bb580; written by no ported code), and the cars' item sound
  channels and network handles +0x740..+0x770 (the muted calls return -1, the game's
  a channel and 0).
* Live race run18 (`Physics=1`, `Race=1`, `Items=1`: the whole race on the C port,
  14,945 steps, 468.8 s): `sim.py from-start --menu --to-end` replays it bit-identically
  with `--c` (8999/8999 steps, positions equal to the physics log to the finish)
  and with the Python port.

## Frame tail: dust, sparks, rain / snow, target lock

The rest of the frame tail 0x421990..0x4219cc, in Python (`race.dust_frame`,
`race.spark_frame`, `tools/tail_412a70.py`, `tools/tail_lock.py`) and C
(`engine/tail_fx.c`: `n2_dust_frame` 0x411460, `n2_spark_frame` 0x411020,
`n2_target_lock` 0x447d00; `engine/tail_misc.c`: `n2_precip_frame` 0x412a70). None of
them makes a presentation call.

* 0x485724 is the precipitation kind (0 none, 1 rain, 2 snow; it was named
  `G_NO_BUMPS`, now `G_PRECIP`): the level load 0x42ec60 clears it and sets it for the
  race conditions rain / snow (via the table 0x430ca0), the world unload clears it. The
  race conditions are i16 +0x1c of the options block (0x4d3e30, copied to 0x4b2fb4):
  0 day, 1 night, 2 rain, 3 snow, 4 fog, 5 evening, 6 morning. The physics step reads
  the same word for the wet-road grip.
* 0x412a70 (only while 0x485724 is set; also called by the replay at 0x43f593) moves
  256 particles (0x49fc50, 0x18 bytes: position, velocity) in a box around the camera
  car 0x4af498, in the yaw part of the camera matrix (written to 0x4a3a50 for the draw
  routines 0x412f20 rain / 0x413120 snow). When 0x499308 is 0 (session or replay
  start) they are placed at random; each frame they move with their velocity plus 10
  x the camera car's, wrap in x and z and respawn at the top with new random x / z.
* The lock-on search of 0x447d00 (crosshair kinds 2 / 3, 2+ cars): every other car
  whose item effect is not already running (slot 7 +0x510, 13 +0x98, 16 +0x500, 17
  +0x50c, 18 +0x508, 19 +0x504 and i16 +0x270 != 0; NaN counts as 0) at a distance
  ahead in (0, 1000) with side offset / distance below 0.2 (NaN passes); the nearest is
  locked (0x4c3190) and the aim point 0x4c4298 set. The test races have no player car
  (0x4ab8c0 = -1), so only the fuzz runs it.

Checks without the game (x86emu, original vs Python and vs C, all written memory):
dust + sparks + target lock 2400 trials, rain / snow 2200 trials, 0 differ; broken
copies caught. `[test] Weather=N` sets the race conditions; `[swap] Tail=1/2` patches
0x421990, 0x421995, 0x4219c7, 0x4219cc (`cport.patch_tail` for `sim.py --c`).

* Shadow race run19 (rain, `Physics=1`, `Race=1`, `Items=1`, `Tail=2`, 4 cars,
  Austria, 24,364 steps): dust, sparks, rain particles and target lock 24,365 calls
  each, 0 differ.
* Live race run20 (rain, everything above `=1`, recorded minimized): 29,342 steps,
  ran to the end; recorded before the rain seed log, so it replays steps 0 and 1 only
  (pre-race seed 1270 draws back, see below).

Replaying rain races: `world.level_conditions` now does the level load's condition
switch (0x42ec97: night flag 0x4b2dbc, 0x485724, fog flag 0x485688 and density
0x4e1790, dusk flag 0x499158) and the surface table gets its wet values; with that
run19 replays past the set-up and step 0. The rain particles respawn depending on the
camera (box frame from the camera matrix 0x485784), which is not replayed, so their
random draws follow the camera. Like the ambient sounds, `Clock=1` wraps the call at
0x4219c7 (whatever it calls by then, the original or the Tail swap) and logs the seed
before (0x80412a70) and after (0x80412a71); `sim.PrecipLog` lets the routine run, checks
the seed before against the log and sets the one after. The first frame's call seeds
the 256 particles and respawns by the camera too, so the search for the seed before the
race counts up to that call's logged seed and takes the logged draws from there.

* Live race run21 (rain, everything `=1`, window open but in the background): 30,424
  steps; `--c from-start --menu --to-end` replays it to the finish (positions equal to
  the physics log, all 30,425 rain calls applied), the Python path 3000/3000 steps.

## Player controls and the scripted player

0x428340 runs for the car whose index is 0x4ab8c0 (driver loop, call 0x41fc5d) instead
of the computer driver 0x429570. Ported to Python (`tools/controls.py`,
`player_controls(m, c, fx)`) and C (`engine/controls.c`, `n2_player_controls(car)`);
each checked against the original in x86emu on fuzzed states (Python 9000 trials, C 4000,
every instruction and branch, negative controls caught). The routine first calls the
input poll 0x448e30 (DirectInput), whose outputs are all it reads from the devices:
key bits u16 0x4d8164 and the bits that changed u16 0x4d8166 (bit k = binding entry k
of the table at 0x4d5000, 0x26 bytes each), steering axis f32 0x4d8158 (to +0x174,
scaled by the assist mode 0x4d4f60) and pedal axis f32 0x4d815c (negative throttle
+0x228, positive brake +0x22c; with option bit 0x10000, braking at a stand selects
reverse). Key bits: 0x1 / 0x2 released gear up / down (0x1 held with entry 3 unbound:
launch count-down +0x2b8), 0x4 held handbrake (+0x2c0), 0x8 held launch (+0x2b8),
0x10 pressed item fire, released item use (slots 0 and 3), after 15 s of race time (8 s
in mode 4), 0x20 / 0x40 pressed next / previous item slot, 0x80 pressed view mode
0x4990c0, 0x100 back onto the road, 0x200 pressed horn. The call at 0x428c04 is the
option-bit test 0x448070(0x10000, 0).

Test races have no player: the session start sets 0x4ab8c0 to -1 while the record
flag is on (0x41ed31). `[test] Player=1` keeps car 0 as the player (the jump at 0x41ed37)
and replaces the input poll at its call sites (0x41ed15, 0x41ed2c in the session start,
0x41ef24 on the end screen, 0x42834b in the controls) by a scripted driver: steering
towards the road point 4 ahead from the car's side axis (+0xf0, +0xfc, +0x108), full
throttle (brakes when far off line at speed), item fire every 600 polls, next slot every
900, back onto the road when stuck for 300 polls after the start; called from the end
screen (return address 0x41ef29, which waits for key 0x1 or 0x2) it taps key 0x1. It uses only the race
state and its poll count and never reads the real keyboard (a test race in the
background cannot pick up keys meant for another program). With `Clock=1` each poll is
logged (0x80448e30 bits | changed << 16, 0x80448e31 steering, 0x80448e32 pedal);
`sim.InputLog` applies them in the replay: the session start's two polls after
`session_start` (which keeps the player with the hook's `keep_player`), then one before
each call of the controls (`race.input_source`). `[swap] Controls=1|2` runs the C port
at 0x41fc5d; its poll goes through n2_fx to the scripted driver (muted in the shadow's
C run: the same values without counting the poll).

Background runs by day: 0x411e60 (called at 0x40ccca when neither night nor fog) reads
back pixels of a locked surface around the sun's screen position (lens flare); hidden
or minimized the lock fails and it reads through a null pointer (run22 first attempts:
access violation at 0x4121a1 after 17 s). It only adds quads to the draw list, so
`Background=1` skips it.

* Race run22 (day, 4 cars, `Player=1`, everything else `=1`, hidden, 3000 steps): the
  scripted player leads; `from-start --menu` replays it 3000/3000 through Python and C.
* Shadow race run23 (`Controls=2`): 3000 calls, 4 differ, each at an item fire press,
  first at the replay recorder 0x4b334c or car +0x744 (item sound channel): the muted
  presentation calls, as with the items.
* Live race run24 (`Controls=1`, the C port drives car 0): 3000 steps, replays
  3000/3000 through Python.
* Live race run25 (`Controls=1`, `ExitAfterStep=0`, hidden): the whole race, 20,651
  steps; the scripted player wins in 4 laps, the race ends 10 s later (session-end word)
  and the end screen takes the tapped key. `from-start --menu --to-end` replays it to
  the end, positions equal to the physics log.

## Replay recorder

0x43a260 records the race once a frame (race loop call 0x421ced; skipped in replay mode
2 while car 0's lap is 0, then the loop zeroes the clock 0x4b3378). 0x43b610 adds a
positional sound event (type 0, 24 bytes), 0x43b6b0 a looped-channel event (type 1, 12
bytes, sound -1 = stop). Ported to Python (`tools/recorder.py`: `record_frame`,
`record_sound`, `record_channel`) and C (`engine/recorder.c`: `n2_record_frame`,
`n2_record_sound`, `n2_record_channel`), each checked against the original in x86emu
(Python 3597 trials, C 3600, every instruction and branch, negative controls caught;
x86emu gives +inf for 0/0 where the x87 gives NaN, which the harnesses model for the
blend weight at 0x43a6ec). The state, five streams with FILE*, buffer and write
pointer (frames 'NIAM' 0x4b3340 / 0x4b335c / 0x4bbd80, skids 'RUPS' 0x4c15d8, clouds
'KLOW' 0x4c01cc, 'TATS' 0x4c01c8, sounds '!DNS' 0x4b3354), is in the header of
`recorder.c`. The recording clock 0x4b3378 (f64) sums the frame dts; frames go out at
15 per second, blended between the previous and the current snapshot of the cars, the
object pools and the camera (two sets, toggled by 0x4bbd94). Frames flush to the file
at 0x8000 bytes, events at 0x2000 (fwrite 0x45c270 through n2_fx / fx('fwrite', ...)).
On run22's snapshots the clock and frame count equal the game's, the first frame is
rebuilt byte for byte, and frames 2..69 match the physics log. The recorder does not
feed back into race state, so the replay (`sim.py`) does not run it.

`[swap] Recorder=1` puts a jmp to the C port at the entries of all three routines (every
caller, game and C code); `=2` shadows the frame routine at 0x421ced.

* Shadow race run26 (`Recorder=2`, 3000 steps): 20 of about 3000 calls differ, each
  first at 0x46ff28 / 0x46ff48 / 0x46ff68, the CRT FILE structures of the recorder's
  files (the frame FILE* 0x4b3340 holds 0x46ff28): the muted fwrite of a buffer flush.
* Live race run27 (`Recorder=1`, 3000 steps): runs; its `Replays/new.rpy` does not parse,
  nor does the original's (control run28): a game ended by `ExitAfterStep` never
  finalizes the file.
* Live race run29 (`Recorder=1`, whole race): 8612 steps, 269.7 s; the game's own `Replays/new.rpy`, written by the C recorder, parses with `tools/rpy.py`: 4046 frames, 269.7 s of footage, all five chunks (NIAM, RUPS, KLOW, TATS, !DNS), 5271 skid quads, 12235 clouds, 238 sounds.

## Camera

The race loop 0x41e710 computes the camera inline, once a frame between the cars' race logic and
the frame's tail: 0x4201a4..0x42041f plays the camera car's sounds (not ported), then with the
network flags 0x4d465c, 0x4da410 and 0x4c5b00 all set it runs the network / attract camera
0x420443..0x42115f (not ported), else the normal camera 0x421164..0x421982:

* the mouse read 0x4492c0 (DirectInput GetDeviceState of the mouse 0x4d4acc: deltas 0x4d4adc /
  0x4d4ad8, cursor 0x4d4f58 / 0x4d4f54, buttons 0x4d4f5c, changed buttons 0x4d82b4; on
  DIERR_INPUTLOST it re-acquires and changes nothing);
* the view mode 0x4990c0: 0 fixed to the car (offset +0x88 / +0x8c), 1 chase camera (distance
  +0x78, height +0x7c, chase point +0x408.., up vector from the road points), 2 fixed to the car
  and tilted by its +0x78 / +0x80; other values keep the last camera. With mouse look (race
  local 0x5c) the mouse moves the mode's two offsets, also kept in the driver profile
  0x4cbfe4 + 0x200 x i16 +0x5c;
* the view offset 0x4d82c0 (option bit 0x2000000 clear) and the rear-view mirror camera
  0x485698..0x4856c4 (option bit 0x10).

It writes 0x485770..0x4857a7 (field of view, position 0x485778, matrix 0x485784) and race-function
locals up to esp+0x107, none of them live afterwards; it reads only local 0x5c. Readers: drawing
0x40bef0, rain / snow 0x412a70, the recorder 0x43a260, the ambient sounds 0x442130. Other writers
(not ported): the reset 0x40ece0, the mouse-orbit block 0x41f7cf..0x41f9e2, replay playback.

Ports: `tools/camera.py` (`camera_frame(m, loc, fx)`, fx 'mouse_state' / 'mouse_acquire') and
`engine/camera.c` (`n2_camera_frame(n2_cam_loc *)`, mouse through n2_fx at the two device-call
addresses 0x4492d2 / 0x4492e4). Both equal the original in x86emu on fuzzed states (3600 and 4000
trials, all 603 instructions and branches; NaN-sign-only and x86emu 0/0 cases counted apart).

`[swap] Camera=1` jumps from 0x421164 to the C block and back to 0x421982 (ebx / ebp are kept,
esi / edi are dead there); `Camera=2` lets the original run, then at 0x421982 runs the C block on
the state saved at 0x421164 with the original's mouse read, compares .data and the locals, and
puts the original's result back. The mouse device call at 0x4492d2 is wrapped (with Camera or
Clock=1): with Clock=1 each read goes to `open2h_clock.bin` (0x804492c0 HRESULT, 0x804492c1..c4
dx, dy, dz, buttons). `sim.py --camera` computes the camera each frame (mouse from that log, none
= no movement); the rain / snow log is then a check of the computed draws instead of their source.

* Shadow run30 (`Camera=2`, 3000 steps, day): 3001 calls, 0 differ (.data and locals).
* Live run31 (`Camera=1`, rain, whole race, 16,223 steps): `sim.py --camera from-start --to-end` replays it to the end with the camera computed, all 16,224 rain calls drawing what the game drew (no longer taken from the log), mouse reads from the clock log; with `--c` 3000/3000. Run21 (rain, before the mouse log) likewise: 30,425 of 30,425 rain calls.

## Damage consequences

Inline in the race loop after the pit stops, 0x421a03..0x421cc5: twelve damage values per car (+0x514, 1 = 100 %).
At 100 % value 1 bursts a tyre (flags 0x18000, sound 6, message 0x46d7a0); values 0, 4 and 8 put the car out of the race
(0x20000); every value is limited to 1. Without the damage option (0x20000), in mode 1 and in replays they are
cleared. With option 0x400000 radio messages at 80 %, 95 % and on retirement (sounds 0x19, 0x17, 0x18; +0x4e0 = level
announced). Ported as `race.car_damage` and in `engine/session.c`. No recorded race reached 100 %, so their replays did
not show that it was missing; it was found by reading. Checked between Python and C with cars that start with one
value at 100 % each: 900 steps, equal.

Search for further gaps (2026-12-12): every call and every write to memory in the race loop 0x41edc1..0x422ed6 outside the ported
blocks, and every function of the program that writes to the car, driver, item or object tables at a fixed address. What was left is
display, keys (F1 to F12, item choice by number), network and the career's results. The
search does not see writes through pointers that are passed along, so it is a strong hint, not a proof.

## Sound logic

Two pieces of the race frame decide what is heard and, on some tracks, draw from the race's
random generator:

* the camera car's sounds, inline 0x4201a4..0x42041f before the camera (engine, skid, horn,
  announcer timers car +0x4e4 / +0x4e8; 0x4ab828 / 0x4ab830 / 0x4ab860 are a stopwatch only the
  debug display reads); after it the original has ebx = the camera car, ebp = its body, esi = 0,
  edi = 1;
* the track's ambient sounds 0x442130(road point), called at the frame's end (0x422cff) with the
  camera car's road point (+0xec, kept in a race local at 0x42198c). Range zones (0x4c1f00, 0x18
  bytes, at most 64) play a sound while the road point is inside their range; a one-shot zone
  draws its first delay and each repeat interval from the race generator (min + rand % (max -
  min), Sounds.txt columns in 0.1 s). Point sounds (0x4c1700, 0x20 bytes) are positioned around
  the camera 0x485778. With sound off (0x46f5dc = 0) it returns before any draw.

The tables are filled at level load (last step of 0x42ec60, code 0x4305ca..0x430c89) from
`Sounds.txt` (definitions, 0x4c2500, 0x30 bytes) and `<level>.SND` (points and ranges); a
sample handle is the running sample count 0x4e2df8 (31 general sounds, 2 per car, then the
ambient samples), so it follows from the files; a sample that does not load fails the level load.
Tracks with drawing zones: Arizona 1-3, Korsika 1 / 3, Australien 2, Aegypten 1, Hawaii 2 and
their reversed layouts; Austria, AustKang, Belgien, Deutschl, Germany, Italien, Kanada never draw.

The sound library 0x452xxx (start 0x452540 / 0x452580, stop, volume, pan, pitch, 3D mode,
listener, channel position, per-frame commit, mixer echo flag 0x4522f0) and the network channels
0x44c000 stay the game's. Only the two start calls return something the logic keeps (a channel
or -1, device-dependent); it only steers later sound calls and the channel fields, never a draw
or game state, so replays need no extra log.

Ports: `tools/sound.py` (`ambient_frame(m, road, fx)`, `car_sounds(m, loc, fx)`),
`tools/sound_load.py` (`load_ambient(m, root, level, fx, track)`, the tables), `engine/sound.c`
(`n2_ambient_frame`, `n2_car_sounds(n2_cam_loc *)`). Fuzz vs x86emu: Python 4000 trials (887/887
instructions, 204/204 branch outcomes), C 10000 trials, loader all 61 levels with a .SND plus
3000 fuzzed, all 0 mismatches; the Python and C routines also equal the original on the logged
calls of run21, run25 and run31 and on the real Arizona / Korsika tables.

`[swap] Sound=1` jumps from 0x442130 to the C routine (the Clock=1 wrapper still logs around it)
and from 0x4201a4 to the C block (back at 0x42041f with the registers above). `Sound=2` shadows
the ambient routine inside the Clock=1 wrapper: the muted C run gets -1 from every start call, so
the channel fields and the sound library's own memory differ by design. `sim.py --sound` loads
the tables from the files, runs the ambient routine at every frame's end (and the first frame's),
and checks the road point and the seed after each call against the clock log.
`sim.py from-start` now takes `--track` / `--level`.

* Shadow run32 (`Sound=2`, Arizona 1, 6000 steps): 6001 calls; the differing blocks are the
  channel fields 0x4c1800 / 0x4c1f40 and the mixer memory 0x4e2d.. / 0x525.. (8 calls drew).
* Live run33 (`Sound=1`, `Camera=1`, Arizona 1, whole race, 23,379 steps, 11 calls drew): `sim.py --camera --sound from-start --track Arizona --level arizona1 --to-end` replays it to the end with the tables loaded from the files and all 23,379 ambient calls computed equal to the log, the 11 draws included; with `--c` 3000/3000. Run32 (draws by the original): 6000/6000, 8 draws computed equal.

## Replay playback

`tools/playback.py` / `engine/playback.c`. The playback frame 0x43f8f0 sets the cars, object pools
and event streams (skids 0x4412c0, clouds 0x4413b0, objects 0x441610, sounds 0x4410c0) from a replay
file that sits whole in memory (no refill). Mode 0x4ba188: 0 = replay viewer (all cars), 1 = race
ghost, 2 = lap ghost (car index + 1 only; the race loop calls the frame at 0x421d49 when 0x4c01d8 is
0). The file is opened by 0x43cd20(path, kind), which also loads the level (0x42ec60) and runs the
viewer loop 0x43d570; ghosts come from 0x43c9c0 / the best lap kept by 0x43bf40. The viewer has 8
camera shot types (jump table 0x43f8d0, cuts 0x4bbdc8); only type 7, the replay's own camera, is
ported. The STUC record's third i16 is the camera car index.

Hook: `[test] Replay=<file>` (relative to the game folder) plays the file in the game's viewer
instead of a test race (0x43cd20(path, 1), as main does for Div\bench.rpy) and ends the game when
the file has played to its end (0x4c01d0 = 1) or after ExitAfterStep viewer frames. The viewer's
clock runs on real time, so frame times differ between runs. `[swap] Playback=1` jumps the playback
frame, the four event players and the lap ghost to C; `=2` shadows the frame (at 0x43e452 in the
viewer, at 0x421d49 in a race). The C half's muted calls: the car-constant routine 0x4253c0 is pure
and runs for real; muted sound calls leave the channel table 0x4bb5b0.. and the sound voices
0x4e5000..0x4e5640 different by design.

Checks: Python and C each 3 x 1000 fuzz trials with 0 mismatches (2249/2249 instructions, the one
missing branch outcome is the no-road-points exit), real-data runs of the run33 replay (2000 frames,
start path byte-equal) and of both ghost modes, negative controls caught. In the game: viewer shadow
19,216 frames, cars and pools equal in every frame (only the sound fields above differ), and a live
run with the C port to the end of the file.

## Next

* Physics swap in the game: done (shadow run10, live run11).
* Race logic + AI swap in the game: done (shadow run12, live run13).
* Items swap in the game: done (shadow run17, live run18).
* Frame tail swap in the game: done (shadow run19, live run20, both in rain).
* Player controls swap in the game: done (shadow run23, live run24, scripted player).
* Full player races: done (run25).
* Replay recorder: done (shadow run26, live run27 / run29).
* Camera: done (shadow run30, live run31).
* Sound logic: done (shadow run32, live run33, Arizona).
* Replay playback: done (viewer shadow + live run35, Arizona replay of run33).
* Next: see the roadmap in the notes (renderer, front end, network reboot).
