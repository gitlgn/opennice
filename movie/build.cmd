@echo off
rem SPDX-License-Identifier: GPL-3.0-or-later
rem Builds build\opennice_movie.exe: the game with the film mode (movie.c). Not part of the release.
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
cd /d %~dp0
if not exist build mkdir build
del /q build\*.obj 2>nul
set G=..\game
set E=..\engine
cl /nologo /c /O2 /W3 /MP /DN2_MOVIE /Fobuild\ %G%\main.c %G%\menu.c %G%\data.c %G%\draw_d3d11.c %G%\audio.c %G%\log.c %G%\demo.c %G%\record.c %G%\ghost.c %G%\arcade.c %G%\video.c %G%\tables.c %G%\career.c %G%\rollback.c %G%\netcheck.c %G%\lan.c %G%\seal.c %G%\nature.c %G%\films.c %G%\alps4.c %G%\n1track.c %G%\n1car.c %G%\keymap.c %G%\pads.c %G%\music.c %G%\steam.c %G%\cheat.c %G%\hdmake.c || exit /b 1
cl /nologo /c /O2 /W3 /MP /fp:precise /DN2_NATIVE /I%G% /Fobuild\ %G%\race.c %G%\n1arms.c %E%\world.c %E%\session.c %E%\sound.c %E%\sound_load.c %E%\road.c %E%\phys_step.c %E%\phys_contact.c %E%\phys_wheel.c %E%\phys_fx.c %E%\race_ai.c %E%\items_ai.c %E%\items_fire.c %E%\items_fx.c %E%\items_pick.c %E%\items_proj.c %E%\tail_fx.c %E%\tail_misc.c %E%\controls.c %E%\nmath.c || exit /b 1
rc /nologo /fo build\opennice.res %G%\opennice.rc || exit /b 1
link /nologo build\*.obj build\opennice.res /OUT:build\opennice_movie.exe /MAP:build\opennice_movie.map d3d11.lib dxgi.lib dxguid.lib d3dcompiler.lib user32.lib gdi32.lib winmm.lib shell32.lib ole32.lib comdlg32.lib ws2_32.lib iphlpapi.lib bcrypt.lib mfplat.lib mfreadwrite.lib mfuuid.lib advapi32.lib delayimp.lib /DELAYLOAD:mfplat.dll /DELAYLOAD:mfreadwrite.dll /DELAYLOAD:d3dcompiler_47.dll || exit /b 1
