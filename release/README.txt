opeNice2 1.0.0
==============

opeNice2 is an open reimplementation of the racing game N.I.C.E. 2 (Synetic 1998, English
title BreakNeck) for today's Windows. Physics and computer drivers are the original's;
graphics, sound, menus and the LAN game are new.

The game itself is NOT included. You need your own installation of N.I.C.E. 2 or
BreakNeck, version 1.0.4 (the GOG.com version, German or English).


Requirements
------------
* Windows 10 or 11, 64 bit
* a graphics card with Direct3D 11 and a current driver
* your own installation of the original (see above)

Nothing else: no DirectX setup, no runtime library. What opeNice2 needs is part of Windows.

The N editions of Windows (without Media Player) lack "Media Foundation". Then opeNice2
plays your own music only as WAV. To add it: Settings > Apps > Optional features >
"Media Feature Pack".


Installation
------------
1. Unpack the folder from the ZIP to a place where you can write, for example
   "Documents\opeNice2". Not into "C:\Program Files": opeNice2 keeps settings, career,
   best laps and replays beside the exe.
2. Start opennice2.exe.
3. On the first start it asks for the folder of the original: choose the folder that holds
   n2_arc.exe, Strecken.txt and the folder Autos.

Windows may warn on the first start ("Windows protected your PC") because the exe is not
signed: "More info" > "Run anyway".

The original is only read, never changed.


Controls
--------
Menus: arrow keys, Enter = go on, Esc = back; gamepad and mouse work as well.
Keys and gamepad in the race: Settings > Controls (free to assign).
In the race as in the original: F1 camera, F2 map, F3 mirror, F4 names, F7 curve arrows,
F8 displays, F12 set-up (training), Esc pause.
F6 in the race puts a mark into the log when something looks odd to you.


Files beside the exe
--------------------
opennice2.ini       settings
opennice2.car       career
opennice2.rec       best laps
opennice2.log       log of the last start
ghosts\, replays\   ghosts and saved replays
demo1998\           cars of the 1998 demo, if you added them

To update, copy the new opennice2.exe and opennice2.map over the old ones.


Reporting a problem
-------------------
Please send:
* what you did and what happened
* opennice2.log (after a crash it names the place)
* the version (top of the main menu) and whether your original is German or English
opennice2.map belongs to the exe: it makes crash places readable and must be of the same
version.


Licence
-------
opeNice2 is under the GNU General Public License, version 3 or later (LICENSE).
N.I.C.E. 2 and BreakNeck are trademarks of their owners. opeNice2 contains no data of the
original.
