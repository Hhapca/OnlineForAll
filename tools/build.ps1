# Builds the core, the tests and the example with Visual Studio 2022, without CMake.
#   .\tools\build.ps1            build
#   .\tools\build.ps1 -Test      build and run the tests
#   .\tools\build.ps1 -Asan      with the address checker of the compiler (slower, finds memory errors)
#   .\tools\build.ps1 -Shared    also OnlineForAll.dll, for Unity, Godot and other engines
param([switch]$Test, [switch]$Asan, [switch]$Shared, [string]$Only = '')
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$where = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path $where)) { throw 'Visual Studio 2022 (or its Build Tools) with C++ is needed.' }
$vs = & $where -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw 'The C++ tools of Visual Studio are not installed.' }
$name = 'release'; $flags = '/O2 /MD'
if ($Asan) { $name = 'asan'; $flags = '/Od /Zi /MD /fsanitize=address' }
$out = "$root\build\$name"
New-Item -ItemType Directory -Force "$out\obj" | Out-Null
$common = "/nologo /std:c++17 /permissive- /W4 /WX /utf-8 /D_HAS_EXCEPTIONS=0 /GR- /MP4 $flags /I`"$root\core\include`""
$lines = @(
    '@echo off',
    "call `"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul || exit /b 1",
    "cd /d `"$out\obj`" || exit /b 1",
    "cl $common /c `"$root\core\src\*.cpp`" `"$root\tests\*.cpp`" || exit /b 1",
    "cl $($common -replace '/std:c\+\+17 /permissive- ', '') /c `"$root\tests\test_c_api.c`" || exit /b 1",
    "lib /nologo /out:`"$out\ofa.lib`" chat.obj crypto.obj directory.obj gameplay.obj net_host.obj ofa_c.obj party.obj session.obj sim_network.obj socket.obj teams.obj types.obj || exit /b 1",
    "link /nologo /debug /out:`"$out\ofa_tests.exe`" main.obj test_*.obj `"$out\ofa.lib`" || exit /b 1",
    "cl $common /Fo`"$out\obj\example_`" `"$root\examples\console\main.cpp`" /Fe`"$out\ofa_console.exe`" `"$out\ofa.lib`" /link /nologo || exit /b 1"
)
if ($Shared) {
    New-Item -ItemType Directory -Force "$out\obj\dll" | Out-Null
    $lines += "cl $common /DOFA_BUILD_SHARED /LD /Fodll/ `"$root\core\src\*.cpp`" /Fe`"$out\OnlineForAll.dll`" /link /nologo || exit /b 1"
}
Set-Content "$out\build.cmd" $lines -Encoding Oem
cmd /c "`"$out\build.cmd`""
if ($LASTEXITCODE -ne 0) { Write-Host 'BUILD FAILED' -ForegroundColor Red; exit 1 }
Write-Host "Built in $out"
if ($Test) {
    if ($Asan) { $env:PATH = (Split-Path (Get-ChildItem "$vs\VC\Tools\MSVC\*\bin\Hostx64\x64\clang_rt.asan_dynamic-x86_64.dll" | Select-Object -Last 1).FullName) + ";$env:PATH" }
    & "$out\ofa_tests.exe" $Only
    exit $LASTEXITCODE
}
