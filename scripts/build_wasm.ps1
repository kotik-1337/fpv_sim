#Requires -Version 5.1
# Сборка WebAssembly (Emscripten) + копирование тестовой страницы в web/.
param(
  [string]$BuildDir = 'build-wasm',
  [switch]$Clean
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$emsdk = if ($env:EMSDK) { $env:EMSDK } else { 'C:\Users\Kot\AppData\Local\emsdk' }

if (-not (Test-Path "$emsdk\upstream\emscripten\em++.bat")) {
  throw "Emscripten not found in $emsdk (choco install emscripten -y)"
}
$env:EMSDK = $emsdk
$env:PATH  = "$emsdk;$emsdk\upstream\emscripten;$env:PATH"
$node = Get-ChildItem "$emsdk\node\*\node.exe" -ErrorAction SilentlyContinue | Select-Object -First 1
$py   = Get-ChildItem "$emsdk\python\*\python.exe" -ErrorAction SilentlyContinue | Select-Object -First 1
if ($node) { $env:EMSDK_NODE = $node.FullName }
if ($py)   { $env:EMSDK_PYTHON = $py.FullName }

$cmake = if (Get-Command cmake -ErrorAction SilentlyContinue) { (Get-Command cmake).Source }
         else { 'C:\Program Files\CMake\bin\cmake.exe' }
$ninja = if (Get-Command ninja -ErrorAction SilentlyContinue) { (Get-Command ninja).Source }
         else { 'C:\ProgramData\chocolatey\lib\ninja\tools\ninja.exe' }
$tc = "$emsdk\upstream\emscripten\cmake\Modules\Platform\Emscripten.cmake"

if ($Clean -and (Test-Path (Join-Path $root $BuildDir))) {
  Remove-Item -Recurse -Force (Join-Path $root $BuildDir)
}

Write-Host "== wasm: configure =="
& $cmake -S $root -B (Join-Path $root $BuildDir) -G Ninja `
  -DCMAKE_BUILD_TYPE=MinSizeRel "-DCMAKE_TOOLCHAIN_FILE=$tc" `
  "-DCMAKE_MAKE_PROGRAM=$ninja"
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "== wasm: build =="
& $cmake --build (Join-Path $root $BuildDir) -j ([Environment]::ProcessorCount)
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

$web = Join-Path $root 'web'
New-Item -ItemType Directory -Force -Path $web | Out-Null
foreach ($f in @('ace.html','ace.js','ace.wasm')) {
  Copy-Item (Join-Path (Join-Path $root $BuildDir) $f) (Join-Path $web $f) -Force
}
Copy-Item (Join-Path $web 'ace.html') (Join-Path $web 'index.html') -Force
$wasm = Get-Item (Join-Path $web 'ace.wasm')
Write-Host "WASM OK: web/index.html (ace.wasm $([math]::Round($wasm.Length/1KB,1)) KB)"
