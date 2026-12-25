@echo off
rem Runs the scene runtime with a pretend game. Pass an animation, or the project's own sample is used.
setlocal
pushd "%~dp0.." || exit /b 1
call "%~dp0..\tools\vs.cmd" || exit /b 1
if not exist build\tests mkdir build\tests
if not exist build\tests\sdk4 mkdir build\tests\sdk4
if not exist build\tests\ufbx.obj cl /nologo /O2 /MT /c vendor\ufbx\ufbx.c /Fobuild\tests\ufbx.obj || exit /b 1
cl /nologo /std:c++17 /utf-8 /W4 /EHsc /O2 /MT /MP /D_CRT_SECURE_NO_WARNINGS tests\sdk4_tests.cpp core\lang.cpp game\stage.cpp game\triggers.cpp core\archive.cpp core\cast.cpp core\tags.cpp core\shelf.cpp core\json.cpp core\pack.cpp core\spots.cpp core\holds.cpp core\timeline.cpp core\tuning.cpp core\rig.cpp core\motion.cpp core\hkx.cpp core\mmd.cpp core\fit.cpp core\sim.cpp build\tests\ufbx.obj /Fobuild\tests\sdk4\ /Febuild\tests\sdk4_tests.exe || exit /b 1
set "SAMPLE=%~1"
if "%SAMPLE%"=="" set "SAMPLE=tests\samples\walk.glb"
rem SDK 4 on the real scene runtime with a pretend game.
build\tests\sdk4_tests.exe "%ProgramFiles(x86)%\Steam\steamapps\common\Crimson Desert" "%SAMPLE%"
exit /b %errorlevel%
