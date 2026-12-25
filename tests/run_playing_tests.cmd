@echo off
rem How the player has packs played, on the scene runtime with a pretend game: their own Loop over its seams (one clip,
rem stages, a hold, a face, outfit actions, an MMD dance and its camera), and exact alignment. The game's own skeletons,
rem read from the installed game.
setlocal
pushd "%~dp0.." || exit /b 1
call "%~dp0..\tools\vs.cmd" || exit /b 1
if not exist build\tests mkdir build\tests
if not exist build\tests\ufbx.obj cl /nologo /O2 /MT /c vendor\ufbx\ufbx.c /Fobuild\tests\ufbx.obj || exit /b 1
cl /nologo /std:c++17 /utf-8 /W4 /EHsc /O2 /MT /MP /D_CRT_SECURE_NO_WARNINGS tests\playing_tests.cpp core\lang.cpp game\stage.cpp game\triggers.cpp core\archive.cpp core\cast.cpp core\tags.cpp core\shelf.cpp core\json.cpp core\pack.cpp core\spots.cpp core\holds.cpp core\timeline.cpp core\tuning.cpp core\rig.cpp core\motion.cpp core\hkx.cpp core\mmd.cpp core\fit.cpp core\sim.cpp build\tests\ufbx.obj /Fobuild\tests\ /Febuild\tests\playing_tests.exe || exit /b 1
build\tests\playing_tests.exe "%ProgramFiles(x86)%\Steam\steamapps\common\Crimson Desert" tests\samples\walk.glb tests\samples\hold-lift
exit /b %errorlevel%
