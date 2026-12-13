#Requires -Version 5.1
# Все доступные на этой машине таргеты: Windows + WASM; Linux — при наличии WSL-дистрибутива.
param([switch]$Clean)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot

& (Join-Path $PSScriptRoot 'build_native.ps1') -Clean:$Clean
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

& (Join-Path $PSScriptRoot 'build_wasm.ps1') -Clean:$Clean
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

$distro = $null
$wslList = wsl --list --quiet 2>$null
foreach ($line in $wslList) {
  $name = ($line -replace '[`0]','').Trim()
  if ($name) { $distro = $name; break }
}
if ($distro) {
  Write-Host "== linux via WSL ($distro) =="
  $linuxRoot = ($root -replace '\\','/') -replace '^([A-Za-z]):', '/mnt/$1'
  wsl -d $distro -- bash -lc "cd '$linuxRoot' && bash scripts/build_linux.sh"
  if ($LASTEXITCODE -ne 0) { Write-Warning "Linux build failed (см. вывод выше)" }
} else {
  Write-Warning "WSL-дистрибутив не найден — Linux-таргет пропущен. Установите: wsl --install -d Ubuntu"
}

Write-Host "ALL TARGETS DONE"
