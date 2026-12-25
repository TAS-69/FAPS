@echo off
rem The simulated skeleton, on the game's own skeletons, without the game.
setlocal
pushd "%~dp0.." || exit /b 1
call "%~dp0..\tools\vs.cmd" || exit /b 1
if not exist build\tests mkdir build\tests
if not exist build\tests\sim mkdir build\tests\sim
if not exist build\tests\ufbx.obj cl /nologo /O2 /MT /c vendor\ufbx\ufbx.c /Fobuild\tests\ufbx.obj || exit /b 1
cl /nologo /std:c++17 /utf-8 /W4 /EHsc /O2 /MT /D_CRT_SECURE_NO_WARNINGS tests\sim_tests.cpp core\lang.cpp core\sim.cpp core\archive.cpp core\rig.cpp core\motion.cpp core\hkx.cpp core\mmd.cpp core\fit.cpp core\spots.cpp build\tests\ufbx.obj /Fobuild\tests\sim\ /Febuild\tests\sim_tests.exe || exit /b 1
build\tests\sim_tests.exe "%ProgramFiles(x86)%\Steam\steamapps\common\Crimson Desert"
exit /b %errorlevel%
