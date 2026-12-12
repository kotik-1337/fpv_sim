@echo off
set GPP=C:\ProgramData\mingw64\mingw64\bin\g++.exe
set PROJ=C:\Users\Kot\Documents\fpv_sim
set OUT=%PROJ%\audit\2026-12-13_01-18-10\tests\audit_physics.exe

echo Compiling...
%GPP% -std=c++14 -O2 -Wall -Wextra -fno-omit-frame-pointer -I%PROJ%\include ^
  %PROJ%\audit\2026-12-13_01-18-10\tests\audit_physics.cpp ^
  %PROJ%\src\physics\rigidbody.cpp ^
  %PROJ%\src\physics\motor.cpp ^
  %PROJ%\src\physics\battery.cpp ^
  %PROJ%\src\physics\aero.cpp ^
  %PROJ%\src\physics\collision.cpp ^
  %PROJ%\src\physics\params.cpp ^
  %PROJ%\src\config\drone_profile.cpp ^
  %PROJ%\src\fc\pid.cpp ^
  %PROJ%\src\fc\filters.cpp ^
  %PROJ%\src\fc\rc_curves.cpp ^
  %PROJ%\src\fc\mixer.cpp ^
  %PROJ%\src\fc\dshot.cpp ^
  %PROJ%\src\fc\fc_config.cpp ^
  %PROJ%\src\fc\fc_bridge.cpp ^
  %PROJ%\src\core\rng.cpp ^
  %PROJ%\src\core\arena.cpp ^
  %PROJ%\src\core\log.cpp ^
  -o %OUT%
if errorlevel 1 goto fail
echo Build OK
goto run

:fail
echo BUILD FAILED
exit /b 1

:run
echo Running tests...
%OUT%
if errorlevel 1 goto testfail
echo TESTS PASSED
exit /b 0

:testfail
echo TESTS FAILED
exit /b 1