#Requires -Version 5.1
# Сборка и тесты Windows-таргета одной командой.
param(
  [string]$BuildDir = 'build',
  [ValidateSet('Release','Debug','MinSizeRel')] [string]$Config = 'Release',
  [switch]$Clean
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot

function Resolve-Tool($name, $fallback) {
  $cmd = Get-Command $name -ErrorAction SilentlyContinue
  if ($cmd) { return $cmd.Source }
  if (Test-Path $fallback) { return $fallback }
  throw "$name not found; install via Chocolatey"
}

$cmake = Resolve-Tool 'cmake'   'C:\Program Files\CMake\bin\cmake.exe'
$ninja = Resolve-Tool 'ninja'   'C:\ProgramData\chocolatey\lib\ninja\tools\ninja.exe'
$mx    = 'C:\ProgramData\mingw64\mingw64\bin'
$gxx   = Resolve-Tool 'g++'     "$mx\g++.exe"
$gcc   = Resolve-Tool 'gcc'     "$mx\gcc.exe"
$ar    = Resolve-Tool 'ar'      "$mx\ar.exe"
$ranlib= Resolve-Tool 'ranlib'  "$mx\ranlib.exe"
$ctest = Join-Path (Split-Path $cmake) 'ctest.exe'

if ($Clean -and (Test-Path (Join-Path $root $BuildDir))) {
  Remove-Item -Recurse -Force (Join-Path $root $BuildDir)
}

Write-Host "== native: configure ($Config) =="
& $cmake -S $root -B (Join-Path $root $BuildDir) -G Ninja `
  "-DCMAKE_BUILD_TYPE=$Config" -DFS_WITH_SDL2=ON `
  "-DCMAKE_MAKE_PROGRAM=$ninja" `
  "-DCMAKE_CXX_COMPILER=$gxx" "-DCMAKE_C_COMPILER=$gcc" `
  "-DCMAKE_AR=$ar" "-DCMAKE_RANLIB=$ranlib"
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "== native: build =="
& $cmake --build (Join-Path $root $BuildDir) -j ([Environment]::ProcessorCount)
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

# Emscripten мог перезаписать PATH без MinGW bin — копируем runtime DLL рядом с exe
$mingwBin = Split-Path $gxx
foreach ($dll in @('libgcc_s_seh-1.dll','libstdc++-6.dll','libwinpthread-1.dll')) {
  $src = Join-Path $mingwBin $dll
  if (Test-Path $src) { Copy-Item $src (Join-Path (Join-Path $root $BuildDir) $dll) -Force }
}

Write-Host "== native: ctest =="
& $ctest --test-dir (Join-Path $root $BuildDir) --output-on-failure --timeout 30
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "NATIVE OK: $(Join-Path $root $BuildDir)\ace.exe"
