# Makes the plugin ready to be copied into a game: dist\OnlineForAll = unreal\OnlineForAll + core.
#   .\tools\package_unreal.ps1
#   .\tools\package_unreal.ps1 -To C:\MyGame\Plugins     straight into a project (replaces the old copy of the plugin)
param([string]$To = '')
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
if (-not $To) { $To = "$root\dist" }
$out = Join-Path $To 'OnlineForAll'
if (Test-Path $out) {
    # only a copy of this plugin may be replaced; what Unreal compiled stays, so the next build is quick
    if (-not (Test-Path "$out\OnlineForAll.uplugin")) { throw "$out exists and is not this plugin: nothing was touched." }
    Remove-Item -Recurse -Force "$out\Source"
}
New-Item -ItemType Directory -Force "$out\Source\OnlineForAll\Core" | Out-Null
Copy-Item "$root\unreal\OnlineForAll\OnlineForAll.uplugin", "$root\LICENSE" $out -Force
Copy-Item "$root\unreal\OnlineForAll\Source\*" "$out\Source" -Recurse -Force
Copy-Item "$root\core\include", "$root\core\src" "$out\Source\OnlineForAll\Core" -Recurse -Force
Write-Host "Plugin ready: $out"
