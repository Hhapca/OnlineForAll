# Compiles the plugin inside the test project and plays a match between two copies of it, without a window.
#   .\tools\test_unreal.ps1                 all
#   .\tools\test_unreal.ps1 -SkipBuild      without compiling
#   .\tools\test_unreal.ps1 -OnlyMatch      only the match
#   $env:OFA_UE_ROOT                        folder of Unreal, if it is not the usual one
param([switch]$SkipBuild, [switch]$OnlyMatch, [int]$Jobs = 2, [ValidateSet('Editor', 'Game')][string]$Target = 'Editor')
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$ue = $env:OFA_UE_ROOT
if (-not $ue) { $ue = 'C:\Program Files\Epic Games\UE_5.7' }
if (-not (Test-Path "$ue\Engine")) { throw "Unreal not found in $ue. Set OFA_UE_ROOT." }
$project = "$root\unreal\TestProject\OFATest.uproject"
$logs = "$root\build\unreal"
New-Item -ItemType Directory -Force $logs | Out-Null
if (-not $SkipBuild -and -not $OnlyMatch) {
    & "$PSScriptRoot\package_unreal.ps1" -To "$root\unreal\TestProject\Plugins"
    $name = 'OFATest'; if ($Target -eq 'Editor') { $name = 'OFATestEditor' }
    # few jobs, no accelerator: Unreal's defaults need more memory than many computers have
    & "$ue\Engine\Build\BatchFiles\Build.bat" $name Win64 Development "-Project=$project" -WaitMutex -NoHotReloadFromIDE -NoUBA "-MaxParallelActions=$Jobs" "-Log=$logs\build.log" | Select-Object -Last 25
    if ($LASTEXITCODE -ne 0) { Write-Host 'BUILD FAILED' -ForegroundColor Red; exit 1 }
}
if ($Target -eq 'Game') { exit 0 }
$editor = "$ue\Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
# first the plugin's own tests
if (-not $OnlyMatch) {
$t = Start-Process $editor "`"$project`" `"-ExecCmds=Automation RunTests OnlineForAll;Quit`" `"-TestExit=Automation Test Queue Empty`" -nullrhi -nosound -unattended -nosplash -nopause -abslog=`"$logs\tests.log`"" -PassThru -WindowStyle Hidden
if (-not $t.WaitForExit(240000)) { Stop-Process -Id $t.Id -Force -Confirm:$false; Write-Host 'PLUGIN TESTS: NO ANSWER'; exit 1 }
$results = Select-String -Path "$logs\tests.log" -Pattern 'Test Completed. Result=\{(\w+)\} Name=\{(\w+)\}'
$results | ForEach-Object { '{0}: {1}' -f $_.Matches[0].Groups[2].Value, $_.Matches[0].Groups[1].Value }
if (@($results | Where-Object { $_.Matches[0].Groups[1].Value -eq 'Success' }).Count -ne 2) { Write-Host 'PLUGIN TESTS FAILED'; exit 1 }
}
# a new folder every time: a copy that did not close may still hold its files
$run = "$logs\match_$(Get-Date -Format yyyyMMdd_HHmmss)"
New-Item -ItemType Directory -Force $run | Out-Null
$common = "`"$project`" /Engine/Maps/Entry -game -nullrhi -nosound -unattended -nosplash -nopause"
function Start-Copy($role) {
    Start-Process $editor "$common -OFARole=$role -abslog=`"$run\$role.log`"" -PassThru -WindowStyle Hidden
}
$free = (Get-CimInstance Win32_OperatingSystem).FreeVirtualMemory / 1MB
if ($free -lt 2.4) { throw ('Only {0:n1} GB of memory left, two copies of Unreal need 2,4: close something and try again.' -f $free) }
$a = Start-Copy 'host'
$b = Start-Copy 'join'
# over when both have given a verdict, or one has failed; normally about a minute
$end = (Get-Date).AddMinutes(4)
do {
    Start-Sleep -Milliseconds 500
    $said = @(Get-ChildItem $run -Filter *.log | Select-String -Pattern 'OFATEST (PASS|FAIL)')
    $failed = @($said | Where-Object { $_.Line -match 'OFATEST FAIL' }).Count
} while ($said.Count -lt 2 -and -not $failed -and (Get-Date) -lt $end)
Start-Sleep 3
foreach ($p in $a, $b) { if (Get-Process -Id $p.Id -ErrorAction SilentlyContinue) { Stop-Process -Id $p.Id -Force -Confirm:$false } }
$lines = Get-ChildItem $run -Filter *.log | Select-String -Pattern 'OFATEST .*' | ForEach-Object { $_.Matches[0].Value }
$lines
$good = @($lines | Where-Object { $_ -match 'OFATEST PASS' }).Count -eq 2
Write-Host $(if ($good) { 'MATCH OK' } else { 'MATCH FAILED' })
exit $(if ($good) { 0 } else { 1 })
