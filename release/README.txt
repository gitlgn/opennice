opennice 1.0.3
==============

opennice is an open reimplementation of the racing game N.I.C.E. 2 (Synetic 1998, English
title BreakNeck) for today's Windows. Physics and computer drivers are the original's;
graphics, sound, menus and the LAN game are new.

The game itself is NOT included. You need your own installation of N.I.C.E. 2 or
BreakNeck, version 1.0.4, from GOG.com (German or English) or Steam:
https://www.gog.com/en/game/nice_2
https://store.steampowered.com/app/853330/


Requirements
------------
* Windows 10 or 11, 64 bit
* a graphics card with Direct3D 11 and a current driver
* your own installation of the original (see above)

Nothing else: no DirectX setup, no runtime library. What opennice needs is part of Windows.

The N editions of Windows (without Media Player) lack "Media Foundation". Then opennice
plays your own music only as WAV. To add it: Settings > Apps > Optional features >
"Media Feature Pack".


Installation
------------
1. Unpack the folder from the ZIP to a place where you can write, for example
   "Documents\opennice". Not into "C:\Program Files": opennice keeps settings, career,
   best laps and replays beside the exe.
2. Start opennice.exe.
3. opennice finds the installation of GOG or Steam by itself (GOG first). Otherwise it asks
   on the first start for the folder of the original: choose the folder that holds
   n2_arc.exe, Strecken.txt and the folder Autos.

Windows may warn on the first start ("Windows protected your PC") because the exe is not
signed: "More info" > "Run anyway".

The original is only read, never changed.


Optional
--------
The main menu's page "Found content" shows what opennice has found on your computer and opens
the page where you get what is missing.

* N.I.C.E. 1 ("Have a N.I.C.E. day!", https://www.gog.com/en/game/have_a_nice_day): brings
  12 tracks, three cars and the ball bearings. The German version (All in One) also has the
  13 tracks of the Track Pack. GOG and Steam installations are found by
  themselves; any other folder:
  Settings > "N.I.C.E. 1 folder".
* German or English: GOG gives you both. The German versions have more (N.I.C.E. 2: six tracks
  and four cars of the Tune-Up; N.I.C.E. 1: the Track Pack). Easiest: install the German
  ones and set opennice to English. How to copy the content into an English installation
  stands in the README of the project's page.
* Cars of the 1998 demo: the Internet Archive keeps the demo of April 1998,
  https://archive.org/details/nice-2-demo (the ISO, 24 MB). Settings > "Add demo cars of
  1998" takes the ISO or the item's ZIP as it is.
* Music: opennice plays the soundtracks of both games when Steam has them installed. They
  are free additions to the games on Steam and need the game there:
  https://store.steampowered.com/app/1285980/ (N.I.C.E. 1, game: app/844940)
  https://store.steampowered.com/app/1286440/ (N.I.C.E. 2, game: app/853330)
  Your own music: Settings > Sound > Titles and folder.
* HD textures: the HD add-on opennice-HD-<version>.zip on the same page as this ZIP, see
  HD-README.txt in it. The first run makes all pictures once on your computer (half an
  hour up to some hours).


Controls
--------
Menus: arrow keys, Enter = go on, Esc = back; gamepad and mouse work as well.
Keys and gamepad in the race: Settings > Controls (free to assign).
Gamepad: Xbox controllers and others that work as one (XInput). Steering wheels, joysticks and
PlayStation controllers are not supported directly. With several connected the one used last
drives; Settings > Controls can fix one.
In the race as in the original: F1 camera, F2 map, F3 mirror, F4 names, F7 curve arrows,
F8 displays, F12 set-up (training), Esc pause.
F6 in the race puts a mark into the log when something looks odd to you.


Files beside the exe
--------------------
opennice.ini        settings
opennice.car        career
opennice.rec        best laps
opennice.log        log of the last start
ghosts\, replays\   ghosts and saved replays
demo1998\           cars of the 1998 demo, if you added them

To update, copy the new opennice.exe and opennice.map over the old ones. For LAN games all
computers need the same version.


Reporting a problem
-------------------
https://github.com/gitlgn/opennice/issues
Please send:
* what you did and what happened
* opennice.log (after a crash it names the place)
* the version (top of the main menu) and whether your original is German or English
opennice.map belongs to the exe: it makes crash places readable and must be of the same
version.


Licence
-------
opennice is under the GNU General Public License, version 3 or later (LICENSE).
N.I.C.E. 2 and BreakNeck are trademarks of their owners. opennice contains no data of the
original.
