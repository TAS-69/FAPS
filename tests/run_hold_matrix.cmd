@echo off
rem Every hold, every way round, with a pretend game and a pretend clock. Pass N to run one scenario in N.
setlocal
pushd "%~dp0.." || exit /b 1
call "%~dp0..\tools\vs.cmd" || exit /b 1
if not exist build\tests mkdir build\tests
if not exist build\tests\matrix mkdir build\tests\matrix
if not exist build\tests\ufbx.obj cl /nologo /O2 /MT /c vendor\ufbx\ufbx.c /Fobuild\tests\ufbx.obj || exit /b 1
cl /nologo /std:c++17 /utf-8 /W4 /EHsc /O2 /MT /MP /D_CRT_SECURE_NO_WARNINGS tests\hold_matrix.cpp core\lang.cpp game\stage.cpp game\triggers.cpp core\archive.cpp core\cast.cpp core\tags.cpp core\shelf.cpp core\json.cpp core\pack.cpp core\spots.cpp core\holds.cpp core\timeline.cpp core\tuning.cpp core\rig.cpp core\motion.cpp core\hkx.cpp core\mmd.cpp core\fit.cpp core\sim.cpp build\tests\ufbx.obj /Fobuild\tests\matrix\ /Febuild\tests\hold_matrix.exe || exit /b 1
build\tests\hold_matrix.exe "%ProgramFiles(x86)%\Steam\steamapps\common\Crimson Desert" tests\samples\walk.glb %1
exit /b %errorlevel%
