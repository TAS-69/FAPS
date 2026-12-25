@echo off
rem MMD cameras on the stage, and dances imported with their camera and faces, with a pretend game: the game's own
rem skeletons, read from the installed game. And first person: the director's view from a role's own eyes against the
rem head as the pretend game draws it, for an MMD dance, a glTF animation and a Skyrim clip; and again in the order the
rem game has things, where a head is recorded only when drawn and the view is put after.
setlocal
pushd "%~dp0.." || exit /b 1
call "%~dp0..\tools\vs.cmd" || exit /b 1
if not exist build\tests mkdir build\tests
if not exist build\tests\ufbx.obj cl /nologo /O2 /MT /c vendor\ufbx\ufbx.c /Fobuild\tests\ufbx.obj || exit /b 1
cl /nologo /std:c++17 /utf-8 /W4 /EHsc /O2 /MT /MP /D_CRT_SECURE_NO_WARNINGS tests\mmd_stage_tests.cpp core\lang.cpp game\stage.cpp game\triggers.cpp core\archive.cpp core\cast.cpp core\tags.cpp core\shelf.cpp core\json.cpp core\pack.cpp core\spots.cpp core\holds.cpp core\timeline.cpp core\tuning.cpp core\rig.cpp core\motion.cpp core\hkx.cpp core\skyrim.cpp core\bsa.cpp core\plugin.cpp core\skydata.cpp core\skyaudio.cpp core\skysound.cpp core\mmd.cpp core\fit.cpp core\sim.cpp game\library.cpp game\director.cpp core\pov.cpp build\tests\ufbx.obj /Fobuild\tests\ /Febuild\tests\mmd_stage_tests.exe ole32.lib || exit /b 1
build\tests\mmd_stage_tests.exe "%ProgramFiles(x86)%\Steam\steamapps\common\Crimson Desert"
exit /b %errorlevel%
