# Porting a routine of n2_arc.exe

Short guide for the next port. Details live in [hook.md](hook.md); addresses are for the
German GOG build 1.0.4. Examples to copy from: camera (`tools/camera.py`, `engine/camera.c`),
sound (`tools/sound.py`, `engine/sound.c`), recorder (`tools/recorder.py`, `engine/recorder.c`).

## Workflow

1. **Analysis note.** Read the routine's code (own notes only; no decompiler output in the repo).
   Write the docstring of the Python port first: globals and structs with offsets, inputs, outputs,
   what is written and dead afterwards, which calls are presentation (sound, draw, input, file I/O),
   which paths are not ported (network, replay) and what the port does there.
2. **Python port**, then check it against the original in `tools/x86emu.py` on recorded states
   ([Checking a reimplementation](hook.md#checking-a-reimplementation)): the same state goes to the
   port and to the original code, then all written memory, the return value and the logged
   presentation calls are compared. Fuzz the recorded state (perturb inputs, force each branch)
   until every instruction and branch outcome of the original was executed; add a deliberately broken
   copy of the port and make sure the check catches it. Count NaN-sign-only and x86emu-0/0 differences
   apart, never silently. `tools/fuzzkit.py` does all of this from a short spec (target, start state,
   mutations, stubbed calls, negative controls; `N2_TEST_DIR` = the test copy); x86emu follows the
   real x87 for 0/0, NaN operands, fist overflow and sqrt of negatives (checked against the CPU).
3. **C port** (`engine/<name>.c`, `.h`), checked against the Python port and the original on the same
   states through `tools/cport.py` (64-bit `engine/build/n2test.dll`, `engine\build_test.cmd`).
   Same fuzz, same coverage, same negative controls
   ([C port and swap](hook.md#c-port-and-swap-engine)). `tools/casevec.py` records cases from the
   verified Python port and replays them against the C function without the emulator (about 7-40x
   faster than the emulator fuzz).
4. **Hook**: `[swap] <Name>=1` (C instead of the original) and `=2` (shadow), see below. Build with
   `hook\build.cmd`.
5. **Race in the test copy**: shadow first (0 differing calls, or only blocks that effects write,
   explained one by one), then live (the whole race; `ExitAfterStep=0`).
6. **Replay check**: `tools/sim.py from-start ... --to-end` on the live run's files, with the
   new Python port switched in (and `--c`) where `sim.py` has a flag for it; the port must reproduce
   what the game did bit for bit. Ports that do not feed back into race state (recorder) are
   checked on their output instead (parse the written file).
7. Append a section to hook.md (what was checked, run numbers, numbers) and a line to the index below.

## Conventions

* **Addresses are absolute** (the exe's), in Python and C alike. Every global gets a named constant
  with its address in a comment; routines are named by their address in the docstring.
* **Presentation, sound, input, file and CRT calls are not ported**: they go through `fx('name', ...)`
  in Python (the harness logs them) and `n2_fx(address, n, args)` in C (`engine/physics.h`; the hook
  calls the game's function, the test build logs the call). The id is the address of the original
  function or call site, arguments in the original's order. The call must happen where the original
  makes it, with the original's arguments (buffers are in engine memory at that moment, e.g. fwrite).
  Where a muted run must not touch the device (shadow), `g_fx_mute` does it in the hook.
* **Mem API.** Python: `physics.Mem(m)`: `f32 i16 i32 u16 u32 f64 read`, `put_f32 put_u32 put_f64
  write`. C (`engine/n2mem.h`): `n2_f32 n2_i32 n2_u32 n2_i16 n2_u16 n2_u8 n2_f64`, `n2_put_*`, `n2_rd`,
  `n2_wr`, `n2_copy`. In the game an address is a pointer; in the test build it goes through a page
  table (`#ifdef N2_TEST`), so never cast an address yourself. Local arrays whose address is passed to
  game code need engine addresses (test build: `cport.SCRATCH_LO`).
* **float32 rounding.** Engine floats are read as double, arithmetic is double, every store to a
  32-bit field is rounded: `physics.f(x)` in Python, `F(x)` in C (both mean "a store"). Do not round
  intermediate values the original keeps on the x87 stack (53-bit precision, control word 0x27F).
  The C build uses SSE2 doubles, `/fp:precise`, no contraction.
* **Integer conversion**: `physics._ftol` / `n2_ftol` for the CRT `_ftol` 0x45c030 (truncation, low
  dword, NaN and out of range give 0). Division: `physics._div` (x87 semantics, no exception on a
  zero divisor); C code uses `n2_div`. `physics.Env.rand` / `n2_rand` is the game's LCG 0x4481a0
  on the seed in memory: call it in the original's order, every draw counts.
* **The game's own sin / cos / fmod / acos in C**: `n2_sin`, `n2_cos`, `n2_fmod` (n2mem.h) call
  0x45c6f4 / 0x45c644 / 0x45c3c0 in the game and the 64-bit ucrt in the test build; `n2_acos_sub`
  (race.h) does the CRT acos 0x45c894 followed by `pi/2 - x` on the x87 stack. The 32-bit ucrt differs
  in the last bit. CRT routines other than these are called by address through `n2_fx`.
* **Inline blocks** (code in the middle of the race function, not a function): the port takes the
  function's stack locals as `n2_cam_loc` (`s[k]` = dword at `[esp + 4k]` of the race function), reads
  only the ones the block really reads, and says which it writes. Python takes the same as a
  dict `loc` keyed by esp offset. The caller (hook stub) must hand back the registers the original
  code expects after the block (see below); say in the header which are dead and which are kept.

## Known x87 traps

* x86emu gives +inf for 0/0; the x87 gives the default NaN (sign bit set). `physics._div` models it;
  harnesses count these cases apart. A NaN's sign can matter later (compares, stores): follow the
  original, and say so in a comment.
* A negative operand of `fsqrt` gives the negative quiet NaN (`x86emu._sqrt87`); in C the game's
  sqrt is called by address.
* `fpatan` / `acos` keep a 64-bit mantissa (the precision control does not apply); `fsin`, `fcos` likewise.
  The emulator models registers as doubles, so its fuzzing cannot see this; any 1-bit difference after
  a `1.57 - acos` or an Euler matrix: suspect these first (`race._acos` uses `decimal`).
* `_ftol` of NaN / overflow is 0, not the integer indefinite of a bare `fistp`.
* The game's `fmod` leaves its result in a CRT scratch double (0x53d3b0); a shadow compare shows it unless
  C goes through `n2_fmod`.
* Where Python and the original disagreed (NaN timers, uninitialised stack words, the mouse buffer), the
  C port follows the original; write the case down in the file header.
* Uninitialised locals and device-dependent results (sound channels, HRESULTs): never part of the
  comparison; they are shadow differences "by design", listed in hook.md with the reason.

## Hook swap patterns (`hook/open2h.c`, `[swap]` in `open2h.ini.example`)

Each key is 0 (off), 1 (C port) or 2 (shadow); read in `swap_setup`, report at exit in `open2h.log`.

* `patch_call(site, expect, target)`: rewrites the target of an `E8` call after checking the old
  target; skipped and logged otherwise. Use for calls with a known caller.
* `patch_jmp(fn, target)`: `E9` at a routine's entry, so every caller (game and C) goes to the port.
  Check the bytes you overwrite yourself (the entry is at least 5 bytes).
* `shadow_call(tab, c_fn, o_fn, car, dt, meshes)`: C first with `g_fx_mute = 1`, .data
  (0x46b000..0x53e914, plus car meshes if asked) saved and put back, then the original runs;
  64-byte blocks that differ are counted per address, the first 20 logged. The game goes on
  with the original's result. For cdecl routines, wrap them with a `hook(args)` that calls it.
* Inline blocks: `naked` stubs (`__declspec(naked)`, x86 MSVC). Live stub: `mov eax, esp / push eax /
  call port / add esp, 4`, put back every register the original code has after the block (`ebx`,
  `ebp`, `esi`, `edi`; see `cam_live_stub`, `cs_live_stub`), `mov eax, END / jmp eax`. Shadow: a *pre*
  stub at the start (`pushad`, `lea eax, [esp+32]`, call save, `popad`, the displaced instructions,
  `push next / ret`) saves .data and the locals; a *post* stub at the end runs the C block on the
  saved state muted, compares, and puts the original's result back (`cam_pre_stub`, `cam_post_stub`).
* Presentation calls that the C port makes go through `n2_fx` (calls the game); calls the shadow's C run
  makes are muted. Device calls with non-deterministic results are logged with `[probe] Clock=1`
  (`open2h_clock.bin`) so `sim.py` can replay them.

## Test copy rules

* Only a **copy** of the game, with the import patched (`tools/patch_import.py`, see hook.md "Loading"),
  never the installed game. `open2h.dll` and `open2h.ini` (from the example) sit next to the exe.
* **Launch hidden**: `Start-Process .\n2_arc.exe -WindowStyle Hidden` (PowerShell), windowed, never
  fullscreen; `[test] Background=1` (the default) keeps the race running unfocused and skips the lens
  flare, whose surface read fails without a visible window. Never start the game in front of the user
  without asking.
  The test race is unattended (`[test] Enable=1`); `Player=1` gives a scripted player.
* `ExitAfterStep=N` ends the game after N car-0 steps (3000 for a shadow run; 0 = the whole race).
* `[probe] Clock=1` logs every `GetTickCount` and mouse read (needed by `sim.py` replays);
  `Snapshot = N,...` writes `open2h_mem_<N>.bin` (about 100 MB each); probes record state around
  routines ([Probes](hook.md#probes-recording-engine-state-inside-a-function)).
* Every run goes to its own **run folder** (`runN`): move `open2h.log`, `open2h_physics.csv`, probe,
  globals, snapshot and clock files there before the next run; the folder is what `cport.py`, `sim.py`
  and `step_check.py` take as `<run dir>`. Run folders stay out of the repo (data, large).
* Keep one change per run; note the ini keys, step count and the result in hook.md.

## Privacy rules (repo files)

* No driver names (the car's +0x38 field and replay files can hold the Windows user name): never in
  logs pasted into docs, tests or commit messages.
* No local paths (user folders, drive letters of the test copy); say "the test copy" or `<run dir>`.
* No game data (tables, textures, track files, replays, memory dumps) and no decompiler output; only
  own descriptions of the code and addresses. Run folders and snapshots are not committed.

## Index: what is ported (Python file / C file -> routines)

* `physics.py` / `phys_step.c`, `phys_wheel.c`, `phys_contact.c`, `phys_fx.c`: physics step 0x431a80 (with
  0x4145e0, 0x414350, 0x439a30, 0x427b80); `road.c`: road_segment 0x4169d0
* `race.py` / `race_ai.c`: driver AI 0x429570, lap 0x426ee0, ranking 0x427520, pit 0x4290f0, slipstream
  0x43a060, road extents 0x428ee0, road_offset 0x4167f0; `cars.py`: car set-up 0x424c50
* `items_*.py` + `race.py` / `items_ai.c`, `items_fire.c`, `items_fx.c`, `items_proj.c`, `items_pick.c`:
  items 0x42c0f0, 0x44a1d0, 0x443fa0, 0x443ef0, 0x447050, 0x442b50, 0x447210, 0x413690.., 0x413240,
  0x444c30.., 0x446060.., 0x445300..
* `race.py`, `tail_412a70.py`, `tail_lock.py` / `tail_fx.c`, `tail_misc.c`: dust 0x411460, sparks 0x411020,
  rain / snow 0x412a70, target lock 0x447d00
* `controls.py` / `controls.c`: player controls 0x428340
* `recorder.py` / `recorder.c`: replay recorder 0x43a260, 0x43b610, 0x43b6b0
* `camera.py` / `camera.c`: race-loop camera block 0x421164..0x421982 (mouse 0x4492c0)
* `sound.py`, `sound_load.py` / `sound.c`: ambient sounds 0x442130, camera car's sounds 0x4201a4..0x42041f,
  level sound tables (loader code 0x4305ca..0x430c89)
* `world.py`: level loader 0x42ec60 and friends (standalone, no C); `sim.py`: whole-race replay from the files
* `playback.py` / `playback.c`: replay playback 0x43f8f0 with 0x4412c0, 0x4413b0, 0x441610, 0x4410c0,
  replay start 0x43cd20 (up to the level load), ghosts 0x43c9c0 / 0x43bf40, viewer shot 7 0x43f526
