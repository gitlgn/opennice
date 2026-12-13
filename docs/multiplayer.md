# Multiplayer: proposal

Status: plan of 2026-12-13, nothing of it is built. Decided: LAN only for now, online stays an option for later (M5 and everything about the rendezvous service wait).

## The original

Up to 8 players through DirectPlay (IPX, TCP/IP, modem, null modem); no split screen. Every machine computes its own car and sends its state; the others move it from the last three
packets (0x438700, hook.md). So there is no common result of a collision, and a changed program can put its car anywhere. opeNice2 does not talk to the original program.

## Measured (opeNice2 c87ad2f, 8 cars, Austria, without weapons)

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
* Check sums of the state once a second. On a difference the host sends its state (packed difference to the start); the same way brings a player back who lost the connection.

Needed in the engine: own `sin`, `cos`, `acos`, `atan2`, `log`; several human drivers (0x4ab8c0 is a single number today, used in physics, race logic and items); save and restore of the
state including the few C variables outside the engine memory; sounds and effects must not start twice when steps are computed again, nor change the random numbers.

## Connection

GameNetworkingSockets (Valve, BSD-3, v1.6.1 of 2026-10-03, no Steam needed): encryption (AES-GCM-256, Curve25519), resending, connection statistics, simulated bad networks, ICE.
Without Steam nobody vouches for the other side's identity: both sides have to prove that they know the invitation's secret, bound to the connection. **To be proved in a prototype.**
Second choice: libjuice (MPL-2.0) with netcode (BSD-3) and libsodium (ISC), all C, more own work.

* LAN: open games are listed on every computer of the same network, found by broadcast. The announcement holds only the game's name, track, players, versions and whether a password is
  set; no Windows user or computer name. It is sent only while a lobby is open, only into the local network; the program listens on no port otherwise and accepts only senders with
  private or link-local addresses. The password is optional; the host can remove players.
* Later, direct: address and port, also through a VPN of the players.
* Online: a small open source rendezvous service exchanges the addresses of those who know the same code; STUN; a TURN relay when no direct way exists. It can be hosted by anybody.

Ruled out: Steam relay (only for games on Steam), Epic Online Services (its agreement forbids combining the SDK with copyleft code; opeNice2 is GPLv3).

## Security rules

Only inputs and menu choices are accepted, in packets of fixed form and limited size; every field is checked; everything before the proof of the secret is limited to a tiny parser and a
rate. No chat, no files, no accounts, no program update from the net. Names: limited length and characters. The reader gets fuzz tests. Players of a direct connection see each other's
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
| M1 | common mathematics, several human drivers, save / restore, rollback | two engines in one test program race through a simulated bad network and end byte-equal |
| M2 | LAN, visible lobby, versions and contents | two computers race |
| M3 | loss of connection: computer takes over, coming back, host leaves | cut lines in tests and by hand |
| M4 | security: proof of the secret, fuzz tests, limits | tests run without findings |
| M5 (later) | online with invitation code, relay | two different internet connections race |
| M6 | fox hunting, death match, weapons, several races with points | |

M1 carries the largest risk and needs no network. The first release of it all stays with people who know each other.

## Open decisions

1. Contents: as above or with driving values. 2. Split screen as an extra. For online, later: invitation code only or also a public list, and who runs the rendezvous service.
