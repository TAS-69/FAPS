@echo off
rem The game's pose steps on memory laid out as the game's: a pose is never written past a character's joints, even
rem when the game builds their skeleton again in the same place. Reads the game's women's skeleton from the installed game.
setlocal
pushd "%~dp0.." || exit /b 1
call "%~dp0..\tools\vs.cmd" || exit /b 1
if not exist build\tests mkdir build\tests
if not exist build\tests\pose mkdir build\tests\pose
if not exist build\tests\ufbx.obj cl /nologo /O2 /MT /c vendor\ufbx\ufbx.c /Fobuild\tests\ufbx.obj || exit /b 1
cl /nologo /std:c++17 /utf-8 /W4 /EHsc /O2 /MT /MP /D_CRT_SECURE_NO_WARNINGS /DFAPS_POSE_TESTS tests\pose_tests.cpp core\lang.cpp game\pose.cpp core\archive.cpp core\rig.cpp core\motion.cpp core\hkx.cpp core\mmd.cpp core\spots.cpp core\fit.cpp core\sim.cpp build\tests\ufbx.obj /Fobuild\tests\pose\ /Febuild\tests\pose_tests.exe || exit /b 1
build\tests\pose_tests.exe "%ProgramFiles(x86)%\Steam\steamapps\common\Crimson Desert"
exit /b %errorlevel%
