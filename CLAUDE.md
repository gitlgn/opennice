# opennice: rules for working on it

Open reimplementation of the racing game N.I.C.E. 2 (1998). `engine/` = the original's simulation in C, exact; `game/` = the native program (plain C, x64, Direct3D 11); `tools/` = Python readers and reference ports; `hook/` = the DLL that compares with the original.

**First read `local/HANDOVER.md` if it exists** (not in the repository: paths, state, wishes and habits of the project's owner). Then `docs/status.md`. Read the other documents only when the work touches them: `features.md`, `formats.md`, `renderer.md`, `career.md`, `multiplayer.md`, `menus.md`, `porting.md`, `hook.md`.

## Never

* Never commit or publish original game data, extracted assets, pictures of them, texts of the game, or verbatim decompiler or disassembler output. Only own code and descriptions of formats. This also holds for the 1998 demo. Only exception (owner, 2026-12-19): the screenshots of the running program for the README in `docs/pictures/`, with two comparison pictures of the original programs (`compare-nice1.jpg`, `compare-nice2.jpg`).
* Never put private data into the repository: names, Windows user or computer names, local paths. Driver 0's name in recordings (+0x38, also in the output of `rpy.py`) is the player's: do not print it.
* Never make the repository public or create a release without the owner's word.
* Never run `game/build/opennice.exe` for tests, nor change or delete the files beside it (`opennice.ini`, `.arc`, `.car`, `.rec`, `ghosts`, `replays`, `demo1998`, logs, marks): they are the player's own. Test with a copy in another folder.
* `--bench`, `--sound` and `--race` only together with `--shot <file>`: without it a window opens.

## How

* Windows only. Build: `game\build.cmd` (Visual Studio 2022, only the Windows SDK), hook: `hook\build.cmd`, test library: `engine\build_test.cmd`. Read a crash (`opennice.log` with `opennice.map`) before building again: the offsets belong to that very program.
* Diagnose from logs and data, do not guess; prove assumptions with a small measurement, best against the original's files.
* The simulation in `engine/` stays exact. Deviations are wanted only in `game/`, where possible as a switch, and each gets a line in `docs/status.md`, "Differences from the original".
* `draw_d3d11.c` is the only file that knows Direct3D.
* C sources are Latin-1 with `\x` escapes for umlauts in strings. Everything a race depends on must come out the same on every computer (LAN).
* Small packages. After each: documents that it touches, commit, push. Then stop and let the owner choose.
