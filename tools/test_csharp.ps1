# Compiles the C# file with the compiler that every Windows has, and tries it with OnlineForAll.dll (.\tools\build.ps1 -Shared).
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$out = "$root\build\release"
if (-not (Test-Path "$out\OnlineForAll.dll")) { throw 'Run .\tools\build.ps1 -Shared first.' }
& "$env:WINDIR\Microsoft.NET\Framework64\v4.0.30319\csc.exe" /nologo /codepage:65001 /platform:x64 /warnaserror "/out:$out\ofa_csharp.exe" "$root\bindings\csharp\OnlineForAll.cs" "$root\bindings\csharp\Check.cs"
if ($LASTEXITCODE -ne 0) { Write-Host 'BUILD FAILED'; exit 1 }
& "$out\ofa_csharp.exe"
exit $LASTEXITCODE
