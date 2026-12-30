@echo off
rem SPDX-License-Identifier: GPL-3.0-or-later
rem Builds build\opennice.exe (64-bit) with Visual Studio 2022. Needs nothing but the Windows SDK.
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
cd /d %~dp0
if not exist build mkdir build
del /q build\*.obj 2>nul
set E=..\engine
cl /nologo /c /O2 /W3 /MP /Fobuild\ main.c menu.c data.c draw_d3d11.c audio.c log.c demo.c record.c ghost.c arcade.c video.c tables.c career.c rollback.c netcheck.c lan.c seal.c nature.c films.c alps4.c n1track.c n1car.c keymap.c pads.c music.c steam.c cheat.c hdmake.c refine.c || exit /b 1
cl /nologo /c /O2 /W3 /MP /fp:precise /DN2_NATIVE /Fobuild\ race.c n1arms.c %E%\world.c %E%\session.c %E%\sound.c %E%\sound_load.c %E%\road.c %E%\phys_step.c %E%\phys_contact.c %E%\phys_wheel.c %E%\phys_fx.c %E%\race_ai.c %E%\items_ai.c %E%\items_fire.c %E%\items_fx.c %E%\items_pick.c %E%\items_proj.c %E%\tail_fx.c %E%\tail_misc.c %E%\controls.c %E%\nmath.c || exit /b 1
rc /nologo /fo build\opennice.res opennice.rc || exit /b 1
link /nologo build\*.obj build\opennice.res /OUT:build\opennice.exe /MAP:build\opennice.map /SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup d3d11.lib dxgi.lib dxguid.lib d3dcompiler.lib user32.lib gdi32.lib winmm.lib shell32.lib ole32.lib comdlg32.lib ws2_32.lib iphlpapi.lib bcrypt.lib mfplat.lib mfreadwrite.lib mfuuid.lib advapi32.lib delayimp.lib /DELAYLOAD:mfplat.dll /DELAYLOAD:mfreadwrite.dll /DELAYLOAD:d3dcompiler_47.dll || exit /b 1
