@echo off
rem SPDX-License-Identifier: GPL-3.0-or-later
rem Builds build\opennice2.exe (64-bit) with Visual Studio 2022. Needs nothing but the Windows SDK.
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
cd /d %~dp0
if not exist build mkdir build
cl /nologo /O2 /W3 /Fobuild\ main.c menu.c data.c draw_d3d11.c /link /OUT:build\opennice2.exe d3d11.lib dxgi.lib dxguid.lib d3dcompiler.lib user32.lib gdi32.lib winmm.lib shell32.lib ole32.lib || exit /b 1
