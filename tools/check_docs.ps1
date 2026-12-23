# Compiles every ```cpp piece of the guides, so the documentation cannot grow old in silence.
# A piece that begins with #include is a whole program; the others are put in a function, with what is in docs_context.h.
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$out = "$root\build\docs"
New-Item -ItemType Directory -Force $out | Out-Null
Get-ChildItem $out -Filter *.cpp | Remove-Item
$total = 0
$utf8 = New-Object Text.UTF8Encoding($false)
foreach ($file in Get-ChildItem "$root\docs", "$root\README*.md" -Recurse -Filter *.md) {
    $text = [IO.File]::ReadAllText($file.FullName) -replace "`r", ''
    $name = $file.Directory.Name + '_' + $file.BaseName
    $n = 0; $body = "#include `"docs_context.h`"`n"
    foreach ($m in [regex]::Matches($text, '(?s)```cpp\n(.*?)\n```')) {
        ++$n; ++$total
        $line = $text.Substring(0, $m.Groups[1].Index).Split("`n").Count
        $code = "#line $line `"$($file.Name)`"`n" + $m.Groups[1].Value + "`n"
        if ($m.Groups[1].Value.StartsWith('#include')) { [IO.File]::WriteAllText("$out\${name}_$n.cpp", $code, $utf8) }
        else { $body += "struct Piece$n : Context { void Run() {`n$code} };`n" }
    }
    if ($n) { [IO.File]::WriteAllText("$out\$name.cpp", $body, $utf8) }
}
$where = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $where -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
Set-Content "$out\check.cmd" @('@echo off', "call `"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul || exit /b 1", "cd /d `"$out`"",
    "cl /nologo /c /std:c++17 /permissive- /utf-8 /W3 /D_HAS_EXCEPTIONS=0 /MP4 /I`"$root\core\include`" /I`"$root\tools`" *.cpp || exit /b 1") -Encoding Oem
cmd /c "`"$out\check.cmd`""
if ($LASTEXITCODE -ne 0) { Write-Host 'DOCS: SOME CODE DOES NOT COMPILE' -ForegroundColor Red; exit 1 }
Write-Host "DOCS OK: $total pieces of code compiled"
