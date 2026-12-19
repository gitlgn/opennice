# SPDX-License-Identifier: GPL-3.0-or-later
# opeNice2 - builds the program and packs the release: local\release\opeNice2-<version>.zip with the exe, its map
# (makes crash places readable), the read-me files in German and English and the licence. Nothing of the original game.
# Beside it opeNice2-HD-<version>.zip, the HD add-on: Real-ESRGAN-ncnn-vulkan and the model 4x-HDCube, both unchanged as
# their makers hand them out (downloaded once into local\hdsrc), with their licences.
$ErrorActionPreference = 'Stop'
$r = Split-Path $PSScriptRoot
$v = (Select-String -Path "$r\game\version.h" -Pattern '#define N2_VERSION "(.+)"').Matches[0].Groups[1].Value
$p = (Select-String -Path "$r\game\version.h" -Pattern '#define N2_NAME "(.+)"').Matches[0].Groups[1].Value
if (Get-Process opennice2 -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq "$r\game\build\opennice2.exe" }) { throw "opennice2.exe is running" }
cmd /c "$r\game\build.cmd" | Select-String -NotMatch '^\w+\.c$'
if ($LASTEXITCODE) { throw "build failed" }
$out = "$r\local\release"
function Pack($name, [scriptblock]$fill) {
    $dir = "$out\$name"
    if (Test-Path $dir) { Remove-Item $dir -Recurse -Force }
    New-Item -ItemType Directory -Force $dir | Out-Null
    & $fill $dir
    $zip = "$out\$name.zip"
    if (Test-Path $zip) { Remove-Item $zip -Force }
    & "$env:SystemRoot\System32\tar.exe" -a -c -f $zip -C $out $name             # Windows' tar: entries with /, which every unzip reads
    if ($LASTEXITCODE) { throw "zip failed" }
    Get-Item $zip | Select-Object Name, Length
}
Pack "$p-$v" {
    param($dir)
    Copy-Item "$r\game\build\opennice2.exe", "$r\game\build\opennice2.map", "$r\LICENSE" $dir
    Copy-Item "$r\release\LIESMICH.txt", "$r\release\README.txt" $dir
}

$src = "$r\local\hdsrc"                                  # the add-on's parts, from where their makers publish them
New-Item -ItemType Directory -Force $src | Out-Null
$get = @{
    'realesrgan.zip' = 'https://github.com/xinntao/Real-ESRGAN/releases/download/v0.2.5.0/realesrgan-ncnn-vulkan-20220424-windows.zip'
    '4x_HDCube_200k.pth' = 'https://github.com/Venomalia/HDcube/raw/main/v1/4x_HDCube_200k.pth'
    'LICENSE-HDCube.txt' = 'https://raw.githubusercontent.com/Venomalia/HDcube/main/LICENSE'
    'LICENSE-Real-ESRGAN-ncnn-vulkan.txt' = 'https://raw.githubusercontent.com/xinntao/Real-ESRGAN-ncnn-vulkan/master/LICENSE'
}
foreach ($f in $get.Keys) { if (!(Test-Path "$src\$f")) { Invoke-WebRequest $get[$f] -OutFile "$src\$f" } }
if (!(Test-Path "$src\realesrgan")) { Expand-Archive "$src\realesrgan.zip" "$src\realesrgan" }
Pack "$p-HD-$v" {
    param($dir)
    New-Item -ItemType Directory "$dir\hdtool" | Out-Null
    Copy-Item "$src\realesrgan\realesrgan-ncnn-vulkan.exe", "$src\realesrgan\vcomp140.dll", "$src\realesrgan\models\realesrgan-x4plus.param", "$src\realesrgan\models\realesr-animevideov3-x4.param", "$src\realesrgan\models\realesr-animevideov3-x4.bin", "$src\4x_HDCube_200k.pth" "$dir\hdtool"
    Copy-Item "$src\LICENSE-HDCube.txt", "$src\LICENSE-Real-ESRGAN-ncnn-vulkan.txt", "$r\release\HD-LIESMICH.txt", "$r\release\HD-README.txt" $dir
}
