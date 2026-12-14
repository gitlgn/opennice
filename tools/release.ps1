# SPDX-License-Identifier: GPL-3.0-or-later
# opeNice2 - builds the program and packs the release ZIP: local\release\opeNice2-<version>.zip with the exe, its map
# (makes crash places readable), the read-me files in German and English and the licence. Nothing of the original game.
$ErrorActionPreference = 'Stop'
$r = Split-Path $PSScriptRoot
$v = (Select-String -Path "$r\game\version.h" -Pattern '#define N2_VERSION "(.+)"').Matches[0].Groups[1].Value
cmd /c "$r\game\build.cmd" | Select-String -NotMatch '^\w+\.c$'
if ($LASTEXITCODE) { throw "build failed" }
$out = "$r\local\release"
$dir = "$out\opeNice2-$v"
if (Test-Path $dir) { Remove-Item $dir -Recurse -Force }
New-Item -ItemType Directory -Force $dir | Out-Null
Copy-Item "$r\game\build\opennice2.exe", "$r\game\build\opennice2.map", "$r\LICENSE" $dir
Copy-Item "$r\release\LIESMICH.txt", "$r\release\README.txt" $dir
$zip = "$out\opeNice2-$v.zip"
if (Test-Path $zip) { Remove-Item $zip -Force }
& "$env:SystemRoot\System32\tar.exe" -a -c -f $zip -C $out "opeNice2-$v"                # Windows' tar: entries with /, which every unzip reads
if ($LASTEXITCODE) { throw "zip failed" }
Get-Item $zip | Select-Object Name, Length
