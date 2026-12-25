@echo off
rem The Hold Hands example (FAPS Examples\Hold Hands, beside this folder) walking on F.A.P.S's own runtime: its session and
rem follower as they ship, through an SDK table that calls the real scene runtime, in a pretend game. Skipped when the
rem example is not there.
setlocal
pushd "%~dp0.." || exit /b 1
set "EXAMPLE=..\FAPS Examples\Hold Hands\src"
if not exist "%EXAMPLE%\session.cpp" (echo Hold Hands example not found beside F.A.P.S: its checks are skipped.& exit /b 0)
call "%~dp0..\tools\vs.cmd" || exit /b 1
if not exist build\tests mkdir build\tests
if not exist build\tests\holdhands mkdir build\tests\holdhands
if not exist build\tests\ufbx.obj cl /nologo /O2 /MT /c vendor\ufbx\ufbx.c /Fobuild\tests\ufbx.obj || exit /b 1
cl /nologo /std:c++17 /utf-8 /W3 /EHsc /O2 /MT /MP /D_CRT_SECURE_NO_WARNINGS /I"%EXAMPLE%" tests\holdhands_tests.cpp "%EXAMPLE%\session.cpp" "%EXAMPLE%\walk.cpp" "%EXAMPLE%\settings.cpp" "%EXAMPLE%\log.cpp" core\lang.cpp game\stage.cpp game\triggers.cpp core\archive.cpp core\shelf.cpp core\cast.cpp core\tags.cpp core\json.cpp core\pack.cpp core\spots.cpp core\holds.cpp core\timeline.cpp core\tuning.cpp core\rig.cpp core\motion.cpp core\hkx.cpp core\mmd.cpp core\fit.cpp core\sim.cpp build\tests\ufbx.obj /Fobuild\tests\holdhands\ /Febuild\tests\holdhands_tests.exe || exit /b 1
set "SAMPLE=%~1"
if "%SAMPLE%"=="" set "SAMPLE=tests\samples\walk.glb"
build\tests\holdhands_tests.exe "%ProgramFiles(x86)%\Steam\steamapps\common\Crimson Desert" "%SAMPLE%"
exit /b %errorlevel%
