# Builds the playable release: the game folder from Spiderweb's installer plus our DLL, launcher, settings,
# translations and readme.
# Usage: powershell -ExecutionPolicy Bypass -File tools/make_dist.ps1
# Writes dist\Nethergate\ and dist\Nethergate-Revived.zip. Needs source\NethFullWinInstaller.exe (see
# tools\build.py), Python 3 with pefile, 7-Zip and Visual Studio 2022 (C++).
$ErrorActionPreference = "Stop"

$root = Split-Path -Parent $PSScriptRoot
$dist = Join-Path $root "dist"
$game = Join-Path $dist "Nethergate"
$zip = Join-Path $dist "Nethergate-Revived.zip"
$sevenZip = "$env:ProgramFiles\7-Zip\7z.exe"
if (-not (Test-Path $sevenZip)) { throw "7-Zip not found: $sevenZip" }

& (Join-Path $root "build.bat")
if ($LASTEXITCODE) { throw "build failed" }

Remove-Item $dist -Recurse -Force -ErrorAction SilentlyContinue
python -I (Join-Path $root "tools\build.py") --out $game
if ($LASTEXITCODE) { throw "tools\build.py failed" }
Copy-Item (Join-Path $root "docs\README-Revived.txt") $game

& $sevenZip a -tzip -mx=7 $zip $game | Out-Null
if ($LASTEXITCODE) { throw "zip failed" }
Write-Output "$zip ($([math]::Round((Get-Item $zip).Length / 1MB)) MB)"
