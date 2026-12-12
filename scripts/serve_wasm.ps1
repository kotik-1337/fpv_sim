#Requires -Version 5.1
# Локальный HTTP-сервер для web/index.html (file:// не работает с WASM).
param([int]$Port = 8765)

$ErrorActionPreference = 'Stop'
$web = Join-Path (Split-Path -Parent $PSScriptRoot) 'web'
if (-not (Test-Path (Join-Path $web 'index.html'))) {
  throw "web/index.html отсутствует — сначала запустите scripts/build_wasm.ps1"
}
Write-Host "Open http://127.0.0.1:$Port/index.html"
python -m http.server $Port --bind 127.0.0.1 --directory $web
