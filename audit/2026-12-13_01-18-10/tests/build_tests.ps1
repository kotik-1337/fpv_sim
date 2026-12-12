# =============================================================================
# ACE FPV Simulator — Audit Test Build Script
# Location: audit/2026-12-13_01-18-10/tests/build_tests.ps1
# Compiles standalone physics/FC audit tests against project sources.
# =============================================================================

$projRoot = "C:\Users\Kot\Documents\fpv_sim"
$gpp = "C:\ProgramData\mingw64\mingw64\bin\g++.exe"
$inc = "-I$projRoot/include"
$std = "-std=c++14"
$opt = "-O2"
$warn = "-Wall -Wextra"

# Source files needed (physics + FC + core, no SDL2/render dependency)
$srcs = @(
    "$projRoot/src/physics/rigidbody.cpp",
    "$projRoot/src/physics/motor.cpp",
    "$projRoot/src/physics/battery.cpp",
    "$projRoot/src/physics/aero.cpp",
    "$projRoot/src/physics/collision.cpp",
    "$projRoot/src/physics/params.cpp",
    "$projRoot/src/config/drone_profile.cpp",
    "$projRoot/src/fc/pid.cpp",
    "$projRoot/src/fc/filters.cpp",
    "$projRoot/src/fc/rc_curves.cpp",
    "$projRoot/src/fc/mixer.cpp",
    "$projRoot/src/fc/dshot.cpp",
    "$projRoot/src/fc/fc_bridge.cpp",
    "$projRoot/src/core/rng.cpp",
    "$projRoot/src/core/arena.cpp",
    "$projRoot/src/core/log.cpp"
)

$srcList = $srcs -join " "

Write-Host "=== Building audit tests with sanitizers ===" -ForegroundColor Cyan

# Build with AddressSanitizer + UndefinedBehaviorSanitizer
$cmd = "& `"$gpp`" $std $opt $warn -fsanitize=address,undefined -fno-omit-frame-pointer $inc `"
    "$projRoot\audit\2026-12-13_01-18-10\tests\audit_physics.cpp`" $srcList `"
    -o `"$projRoot\audit\2026-12-13_01-18-10\tests\audit_physics.exe`""

Write-Host $cmd
iex $cmd

if ($LASTEXITCODE -ne 0) {
    Write-Host "BUILD FAILED" -ForegroundColor Red
    exit 1
}

Write-Host "=== Build succeeded ===" -ForegroundColor Green
Write-Host "=== Running tests ===" -ForegroundColor Cyan

$runCmd = "& `"$projRoot\audit\2026-12-13_01-18-10\tests\audit_physics.exe`""
Write-Host $runCmd
iex $runCmd

if ($LASTEXITCODE -ne 0) {
    Write-Host "TESTS FAILED" -ForegroundColor Red
    exit 1
}

Write-Host "=== ALL TESTS PASSED ===" -ForegroundColor Green