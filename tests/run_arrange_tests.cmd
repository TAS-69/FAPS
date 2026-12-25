@echo off
rem How the Studio lays its timeline out, held against what is played, and what it shows of it (core\arrange.h, core\timeview.h).
setlocal
pushd "%~dp0.." || exit /b 1
call "%~dp0..\tools\vs.cmd" || exit /b 1
if not exist build\tests\arrange mkdir build\tests\arrange
if not exist build\tests\ufbx.obj cl /nologo /O2 /MT /c vendor\ufbx\ufbx.c /Fobuild\tests\ufbx.obj || exit /b 1
cl /nologo /std:c++17 /utf-8 /W4 /EHsc /O2 /MT /MP /D_CRT_SECURE_NO_WARNINGS tests\arrange_tests.cpp core\lang.cpp core\json.cpp core\pack.cpp core\spots.cpp core\timeline.cpp core\rig.cpp core\motion.cpp core\hkx.cpp core\mmd.cpp core\fit.cpp build\tests\ufbx.obj /Fobuild\tests\arrange\ /Febuild\tests\arrange_tests.exe || exit /b 1
build\tests\arrange_tests.exe
exit /b %errorlevel%
