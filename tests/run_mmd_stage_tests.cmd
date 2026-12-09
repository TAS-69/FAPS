@echo off
rem MMD cameras on the stage, and dances imported with their camera and faces, with a pretend game: the game's own
rem skeletons, read from the installed game.
setlocal
pushd "%~dp0.." || exit /b 1
call "%~dp0..\tools\vs.cmd" || exit /b 1
if not exist build\tests mkdir build\tests
if not exist build\tests\ufbx.obj cl /nologo /O2 /MT /c vendor\ufbx\ufbx.c /Fobuild\tests\ufbx.obj || exit /b 1
cl /nologo /std:c++17 /utf-8 /W4 /EHsc /O2 /MT /MP /D_CRT_SECURE_NO_WARNINGS tests\mmd_stage_tests.cpp game\stage.cpp game\triggers.cpp core\archive.cpp core\json.cpp core\pack.cpp core\spots.cpp core\holds.cpp core\timeline.cpp core\tuning.cpp core\rig.cpp core\motion.cpp core\hkx.cpp core\skyrim.cpp core\mmd.cpp core\fit.cpp core\sim.cpp game\library.cpp game\director.cpp build\tests\ufbx.obj /Fobuild\tests\ /Febuild\tests\mmd_stage_tests.exe ole32.lib || exit /b 1
build\tests\mmd_stage_tests.exe "%ProgramFiles(x86)%\Steam\steamapps\common\Crimson Desert"
exit /b %errorlevel%
