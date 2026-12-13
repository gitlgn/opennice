@echo off
rem SPDX-License-Identifier: GPL-3.0-or-later
rem Builds and runs lan_fuzz.c with the address sanitizer (Visual Studio 2022).  lan_fuzz.cmd [rounds] [seed]
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
cd /d %~dp0
if not exist ..\game\build\fuzz mkdir ..\game\build\fuzz
set O=..\game\build\fuzz
cl /nologo /c /Od /Zi /W3 /fsanitize=address /RTC1 /DSIDE=a /Fo%O%\a.obj /Fd%O%\f.pdb lan_fuzz.c || exit /b 1
cl /nologo /c /Od /Zi /W3 /fsanitize=address /RTC1 /DSIDE=b /Fo%O%\b.obj /Fd%O%\f.pdb lan_fuzz.c || exit /b 1
cl /nologo /c /Od /Zi /W3 /fsanitize=address /RTC1 /Fo%O%\m.obj /Fd%O%\f.pdb lan_fuzz.c || exit /b 1
link /nologo /DEBUG /INCREMENTAL:NO %O%\a.obj %O%\b.obj %O%\m.obj /OUT:%O%\lan_fuzz.exe ws2_32.lib iphlpapi.lib bcrypt.lib || exit /b 1
%O%\lan_fuzz.exe %*
