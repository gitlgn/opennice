# Multiplayer: proposal

Status: M1 to M4 and M6 are done (2026-12-13), the rest is a plan. Decided: LAN only for now, online stays an option for later (M5 and everything about the rendezvous service wait).

## The original

Up to 8 players through DirectPlay (IPX, TCP/IP, modem, null modem); no split screen. Every machine computes its own car and sends its state; the others move it from the last three
packets (0x438700, hook.md). So there is no common result of a collision, and a changed program can put its car anywhere. opennice does not talk to the original program.

## Measured (opennice c87ad2f, 8 cars, Austria, without weapons)

| What | Result |
|---|---|
| One step of 1/60 s | 0.035 ms: 12 steps computed again (200 ms) take about 0.4 ms of the 16.7 ms of a picture |
| Two runs on the same machine | the whole engine memory (9.2 MB) is equal after 1200 steps |
| State changed in one step / in 60 steps | 7 pages of 4 KB, about 7 KB packed |
| `sin`, `cos`, `acos` of the C library with and without FMA | about 1 % (sin, cos) and 0.5 % (acos) of the results differ: not the same on every processor |

## Design: common simulation with host-confirmed inputs and rollback

* Every machine computes the whole race from the same start. Only inputs travel (keys, steering, pedal: a few bytes a step, each packet repeats the last ones, so lost packets do no harm).
* The host decides which input counts for which step and sends the confirmed list. It never waits for anybody: a missing input is the last known one, after some seconds the computer drives.
* The own car reacts at once. Cars of the others are predicted from their last input; when the confirmed input differs, the engine goes back to that step and computes forward again. The
  picture glides to the corrected place.
* Check sums of the state once a second. On a difference, or after a long break, a computer gets all decided inputs and computes the race again from the start (see "As built (M3)").

### As built (M1)

* `engine/nmath.c`: own `n2_sin`, `n2_cos`, `n2_atan2`, only + - * / and `floor`. `tools/nativemath.py` has the same formulas, so `native_check.py` still compares byte for byte.
* Several people (`engine/n2mem.h`): a page the original does not have (`N2_OWN`) holds a bit for each car driven by hand and for each its keys of the step before, its wishes (gears, reverse
  gear) and the car it aims at. `n2_person(c)` replaces the comparisons with 0x4ab8c0. Who has finished is driven by the computer, as in the original. The hook DLL and single races keep the
  one player. Everybody has the progressive steering.
* What only the own picture needs stays out of the race: rain, snow and ambient sounds draw their random numbers apart; the kind of view (0x4990c0), which decides about smoke at the front
  wheels, is the same for all. The check sum skips six words: watched car, message text and time, two gaps of the watched car.
* Only the cars of the race are loaded, in order of their names, so other cars in somebody's folder do not shift the memory.
* `race_keep` / `race_back` (`game/race.c`): Windows' write watch tells which pages a step wrote; about 200 pages (820 KB) in a race of 8 with weapons. The recording is cut back, too.
* `game/rollback.c`: one kept race after the last decided step; every tick goes back there, computes the decided steps, keeps, and goes on with guesses. No network in it: it writes and reads
  messages (at most 1200 bytes, all fields checked). A missing input is decided after 15 steps (250 ms); after 3 s without a message the computer drives, with fresh inputs the player has the
  wheel again. (Since M3 there is no limit for the break.)
* `opennice.exe <game dir> --check-net track level cars people steps [delay= jitter= loss= cut= ...]` (`game/netcheck.c`): several computers in one program with a made-up bad line. All
  check sums have to agree with each other and with a plain run of the decided inputs.

| Checked | Result |
|---|---|
| 8 people, 5 minutes, 60 ms +- 20 one way, 5 % lost | same race, 0.4 ms a tick |
| 5 people, weapons, rain, 150 ms +- 60, 20 % lost | same race, 0.8 ms a tick, at most 29 steps again |
| death match, 100 ms, 15 % lost, one computer off for 8 s | same race, it comes back |
| one computer off for 25 s | comes back |
| with and without FMA (as on an older processor) | same last check sum |
| 30 % damaged messages on top | nothing breaks, the differences are noticed |

### As built (M2)

* `game/lan.c`: UDP of Windows itself, no library yet. The game opened by the host answers at port 52098 (or one of the three after it); somebody who looks asks every second by broadcast
  and at the own computer. So only the host needs the firewall's permission. Addresses outside private networks are ignored, sending and receiving. Every message is a repetition of what is
  the case (lobby 10 a second), so nothing has to be sent again; the race's messages are those of `rollback.c`.
* Lobby (`SCREEN_LAN`, `SCREEN_LOBBY` in `menu.c`) with the original's pictures `Netzwerk` and `netwait`. The host chooses track, conditions, laps, computer drivers and race options, everybody
  the own car; the clients' own settings come back afterwards. "Funny Car allowed" (off at first): only then can anybody choose the car of the cheat MACHTHREE; it
  travels with the rules (`LAN_PROTO` 5; 6 adds the weapons: the option off / all / eight chosen in the rules, the eight of each seat, and the loads of every car in the race), and the host replaces it should a seat still hold it. Computer drivers never get it. Cheats themselves do nothing in a LAN. It starts when all are ready and nobody lacks a car or the track; the lobby names what is missing at whom.
* Versions: only the same version of opennice plays together (`LAN_VERSION`, made from `version.h`; owner's decision 2026-12-19: all players are expected to update). Others are listed as older or newer but cannot be chosen. Between two versions under development `LAN_PROTO` has to be raised when the messages change.
* Files: each computer sums up what its engine loads (program tables, track, car types, each car). If that differs, the race does not begin and the lobby says whose files differ. The program's sum takes only what the engine reads of `n2_arc.exe` (its constants and the few data it names, not the texts of the messages), so the German and the English game race together; `--check-race` prints it (the same for both, 2026-12-14).
* Outside `race.c` car 0 is always the own one: own car and car 0 change places in all functions and in the recording, so displays, camera and results needed no change.
* Sound: what a step starts gets the same voice when it is computed again; wrongly guessed lasting sounds are ended; engines and the track's sounds run once a tick beside the race.
* A client that gives up leaves the race, the computer drives on. (What happens without the host has changed with M3.)
* `--lan open` / `--lan join` (with `N2_LAN` = number of players): a race without hands for tests, with check sums in the log.

Checked with two to four programs on one computer: same check sums, one killed in the race (the computer drives on, the others stay equal), one giving up, two rounds one after the other, host killed, a car that one does not have.
Two real computers by cable (2026-12-19; AMD and NVIDIA graphics, two kinds of Ryzen): same check sums, the line dead for 20 s and back, the host gone, a lap driven by hand.
The lobby shows the own car in 3D with its values while car or paint is chosen, else the map of the host's track.
Not checked: WLAN, weapons and N.I.C.E. 1 tracks between two real computers, the firewall's question on a fresh computer, loading times that differ much.

Deviations from the plan above: GameNetworkingSockets is not needed for a LAN and would have to be built with its own dependencies; it stays the choice for online.

### As built (M3)

* **No state of the engine travels.** Everybody keeps all decided inputs (34 bytes a step, 7 MB an hour). Who needs the race gets them packed (message 4 of `rollback.c`) and computes it
  again from the start, 240 steps a tick: a minute of race takes about a quarter of a second. So nothing that arrives is ever copied into the engine, and it works for a program that was
  started anew. The display shows how far it is; steps made up for are silent.
* Way back: the seat stays reserved until the race ends. With the program still running the player is simply there again (also with another address); after a restart the game is in the list
  ("race is on") and can be chosen, the name decides which seat. Somebody who was not in the race is refused. Meanwhile the computer drives.
* The host is gone (`look_for_heirs` in `lan.c`): everybody knows the addresses of all. After 3 s of silence those who are left tell each other how many decided steps they have; after 6 s
  the one with the most (then the lowest seat) is the host. At once when the host said goodbye. Who hears nobody at all goes on alone after 12 s. Someone who still hears the host says so,
  and then nobody takes over.
* Two hosts, because the line was broken in the middle: when they hear each other again, the one with more players stays (then the lower seat); the other computes the race again from the
  start with that host's inputs. Its own race since the break is lost.
* The host can give up now without ending the race for the others. The new host also answers those who look for games, and stays host in the lobby afterwards.
* A wrong check sum: the computer begins again from the start, three times at most.

| Checked | Result |
|---|---|
| `--check-net`: off for 45 s; off for 45 s and started anew (15 % lost, 100 +- 40 ms) | same race |
| `--check-net`: host breaks down (`gone=`), and is there again later (`home=`) | same race |
| `--check-net`: a mistake made on purpose (`spoil=`) | noticed and healed, same race |
| 2 programs, one killed and started again | back within a second after loading, same check sums |
| 2 programs, the line dead for 30 s | both go on, one race again afterwards |
| 3 programs, host killed and started again / window closed / line dead for 20 s | another takes over, the old one comes back, same check sums |
| 4 programs, host killed, another without a line for 14 s | two hosts for a moment, then one race of all four |

All on one computer. Not checked: real cables and WLAN, a computer that sleeps. `N2_CUT=from,for` (seconds) makes the line dead in a `--lan` test.

### As built (M4)

* `game/seal.c`: everything but the search for games is sealed, with what Windows brings (CNG): a new P-256 key pair for every game that is opened or joined, AES-256-GCM with one key for each
  direction, a 64-bit counter as nonce that also refuses repeated messages. Keys: SHA-256 of the common ECDH secret, HMAC with the stretched password (PBKDF2-SHA256, 300 000 rounds, 16
  random bytes of the game as salt), then HMAC for each direction over both public keys.
* Each two computers have keys of their own: the host's lobby message tells the public keys of all, so nobody can speak for another, and nothing changes when another one becomes the host.
  A player is known by the key, no longer by the address.
* The password is optional and typed into the same field by the one who opens and those who join. It never travels and is never written to a file. After five wrong ones the address waits
  30 s; ten tries a second are looked at in all, sixty questions of those who search are answered. An answer is never longer than the question.
* The host removes a player in the lobby (Enter twice on the name); the address does not come in again while the game is open.
* Numbers from the net have the limits of the menus. Names of files are letters, digits, `_` and `-` only, and have to be in the own lists of cars and tracks.
* `tools\lan_fuzz.cmd [rounds] [seed]`: the real `lan.c`, `rollback.c` and `seal.c` twice in one program with a made-up network, built with the address sanitizer. Messages changed, cut,
  repeated and made up from outside, and wrong contents from somebody who is in. 3600 games, 2 million messages, 270 000 of them with harmful contents: no access outside the memory, and
  what comes from outside never disturbed a game.

What it does not protect from:

* **Games without a password are open** to everybody in the network; the messages are sealed, but nobody vouches for who is on the other side. A seat that is empty in a running race goes to
  whoever gives its name (and knows the password).
* Somebody who pretends to be the host can try passwords offline after a player has tried to join there. A password of four random words or twelve random signs withstands that. A method
  without this weakness (PAKE) is not among what Windows brings; to be looked at again for online.
* Players trust each other: somebody in the race can claim to be the new host when the line to the old one is broken, and a changed program can drive as it likes, though only its own car.
* Somebody in the same network can always flood it.

### As built (M6)

* Kinds of race for the LAN, chosen by the host in the lobby: ordinary race, fox hunt, death match; with or without weapons (the death match always has them). The rules are the engine's, as in
  career.md; the race options carry the kind, so the rollback needed nothing new.
* Fox hunt: the fox is a player by name or in turn, starts from the first place, everybody else hunts, the computer drivers too. It is caught when it loses the lead for 30 s, is wrecked, or
  anybody else finishes first.
* Number of races (the original has it, too): 1 to 20; track, kind and options can change in between. Points by place as in the arcade game (10, 6, 4, 3, 2, 1); own: fox hunt 9 for a fox that
  escapes and 1 for each hunter, else 5 for each hunter and 1 for the fox. The host adds them up and tells them in the lobby's messages, so they survive a new host; who comes back by name
  between two races keeps the own points.
* The end, by the race's own clock and so at the same moment for all: ordinary races 6 s after all players are through, at the latest a minute after the first player or three after the first
  computer driver has finished (a text counts the last 30 s); the hunt 6 s after it is decided; the death match 6 s after only one drives, or 20 s after the
  last player is out. Who is out can watch the other cars (C, or X on the gamepad). A host that leaves the race after the own finish hands it over, as when giving up.

## Connection

GameNetworkingSockets (Valve, BSD-3, v1.6.1 of 2026-10-03, no Steam needed): encryption (AES-GCM-256, Curve25519), resending, connection statistics, simulated bad networks, ICE.
Without Steam nobody vouches for the other side's identity: both sides have to prove that they know the invitation's secret, bound to the connection. **To be proved in a prototype.**
Second choice: libjuice (MPL-2.0) with netcode (BSD-3) and libsodium (ISC), all C, more own work.

* LAN (as planned; see "As built (M2)"): open games are listed on every computer of the same network, found by broadcast. The announcement holds only the game's name, track, players, versions and whether a password is
  set; no Windows user or computer name. It is sent only while a lobby is open, only into the local network; the program listens on no port otherwise and accepts only senders with
  private or link-local addresses. The password is optional; the host can remove players.
* Later, direct: address and port, also through a VPN of the players.
* Online: a small open source rendezvous service exchanges the addresses of those who know the same code; STUN; a TURN relay when no direct way exists. It can be hosted by anybody.

Ruled out: Steam relay (only for games on Steam), Epic Online Services (its agreement forbids combining the SDK with copyleft code; opennice is GPLv3).

## Security rules

Only inputs and menu choices are accepted, in packets of fixed form and limited size; every field is checked; everything before the proof of the secret is limited to a tiny parser and a
rate (done, see M4). No chat, no files, no accounts, no program update from the net. Names: limited length and characters. The reader gets fuzz tests. Players of a direct connection see each other's
IP address (a "relay only" switch avoids that).

## Versions and contents

* The first message has a form that never changes: protocol number, version of the simulation, program version. Races need the same *simulation* version; a release that changes only menus
  or graphics keeps it. Otherwise: "host has 1.3, you have 1.2: please update", with the address of the releases. Games of other versions are listed grey.
* Contents: a check sum for each car and track over those files the simulation reads (not textures and sounds), so different language versions can play together as long as these are
  equal. The lobby offers what all have; the rest is grey with the name of who lacks it. The 1998 demo's cars are treated as an optional package: the lobby points to the import.
* No transfer of game data: it belongs to its owners, and received files would feed readers that were written for trusted files. Possible later: the driving values of a missing car as plain
  checked numbers, drawn with another car's body; free contents made by players, with check sums, after the readers are hardened.

## Packages

| | Contents | Done when |
|---|---|---|
| M1 (done) | common mathematics, several human drivers, save / restore, rollback | two engines in one test program race through a simulated bad network and end byte-equal |
| M2 (done) | LAN, visible lobby, versions and contents | two computers race |
| M3 (done) | loss of connection: computer takes over, coming back, host leaves | cut lines in tests and by hand |
| M4 (done) | security: proof of the secret, fuzz tests, limits | tests run without findings |
| M5 (later) | online with invitation code, relay | two different internet connections race |
| M6 (done) | fox hunting, death match, weapons, several races with points | all kinds run through with several programs |

For M2 (the user's wish): take over pictures and options of the original where they make sense, e.g. its multiplayer screens (`Backs\Netzwerk`, `Backs\Netwait`) and the number of races.

The first release of it all stays with people who know each other.

## Open decisions

1. Contents: as above or with driving values. 2. Split screen as an extra. For online, later: invitation code only or also a public list, and who runs the rendezvous service.
