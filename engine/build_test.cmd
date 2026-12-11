@echo off
rem SPDX-License-Identifier: GPL-3.0-or-later
rem Builds build\n2test.dll (64-bit) for tools\cport.py with Visual Studio 2022.
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
cd /d %~dp0
if not exist build mkdir build
cl /nologo /O2 /W3 /fp:precise /LD /DN2_TEST /Fobuild\ n2test.c road.c phys_step.c phys_contact.c phys_wheel.c phys_fx.c race_ai.c items_ai.c items_fire.c items_fx.c items_pick.c items_proj.c tail_fx.c tail_misc.c controls.c recorder.c camera.c sound.c playback.c /link /OUT:build\n2test.dll /IMPLIB:build\n2test.lib || exit /b 1
