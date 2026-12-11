@echo off
rem SPDX-License-Identifier: GPL-3.0-or-later
rem Builds open2h.dll (32-bit) with Visual Studio 2022, with the C port from ..\engine.
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars32.bat" >nul
cd /d %~dp0
if not exist build mkdir build
cl /nologo /O2 /W3 /MT /LD /fp:precise /D_CRT_SECURE_NO_WARNINGS /I..\engine /Fobuild\ open2h.c ..\engine\road.c ..\engine\phys_step.c ..\engine\phys_contact.c ..\engine\phys_wheel.c ..\engine\phys_fx.c ..\engine\race_ai.c ..\engine\items_ai.c ..\engine\items_fire.c ..\engine\items_fx.c ..\engine\items_pick.c ..\engine\items_proj.c ..\engine\tail_fx.c ..\engine\tail_misc.c ..\engine\controls.c ..\engine\recorder.c ..\engine\camera.c ..\engine\sound.c ..\engine\playback.c /link /DEF:open2h.def /OUT:build\open2h.dll /IMPLIB:build\open2h.lib user32.lib kernel32.lib || exit /b 1
