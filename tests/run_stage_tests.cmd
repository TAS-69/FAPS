@echo off
rem Runs the scene runtime with a pretend game. Pass an animation, or the project's own sample is used.
setlocal
pushd "%~dp0.." || exit /b 1
call "%~dp0..\tools\vs.cmd" || exit /b 1
if not exist build\tests mkdir build\tests
if not exist build\tests\ufbx.obj cl /nologo /O2 /MT /c vendor\ufbx\ufbx.c /Fobuild\tests\ufbx.obj || exit /b 1
cl /nologo /std:c++17 /utf-8 /W4 /EHsc /O2 /MT /MP /D_CRT_SECURE_NO_WARNINGS tests\stage_tests.cpp core\lang.cpp game\stage.cpp game\triggers.cpp core\archive.cpp core\shelf.cpp core\cast.cpp core\tags.cpp core\json.cpp core\pack.cpp core\spots.cpp core\holds.cpp core\timeline.cpp core\tuning.cpp core\rig.cpp core\motion.cpp core\hkx.cpp core\mmd.cpp core\fit.cpp core\sim.cpp build\tests\ufbx.obj /Fobuild\tests\ /Febuild\tests\stage_tests.exe || exit /b 1
set "SAMPLE=%~1"
if "%SAMPLE%"=="" set "SAMPLE=tests\samples\walk.glb"
rem A held ankle lifted over a face-down body, played through: no part may jerk between frames.
if "%FAPS_PACK_DIR%"=="" set "FAPS_PACK_DIR=%CD%\tests\samples\hold-lift"
build\tests\stage_tests.exe "%ProgramFiles(x86)%\Steam\steamapps\common\Crimson Desert" "%SAMPLE%"
exit /b %errorlevel%
