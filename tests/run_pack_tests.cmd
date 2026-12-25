@echo off
rem Packs, sharing and the timeline.
setlocal
pushd "%~dp0.." || exit /b 1
call "%~dp0..\tools\vs.cmd" || exit /b 1
if not exist build\tests mkdir build\tests
if not exist build\tests\ufbx.obj cl /nologo /O2 /MT /c vendor\ufbx\ufbx.c /Fobuild\tests\ufbx.obj || exit /b 1
cl /nologo /std:c++17 /utf-8 /W4 /EHsc /O2 /MT /D_CRT_SECURE_NO_WARNINGS tests\pack_tests.cpp core\lang.cpp core\json.cpp core\pack.cpp core\spots.cpp core\timeline.cpp core\rig.cpp core\motion.cpp core\hkx.cpp core\mmd.cpp core\fit.cpp build\tests\ufbx.obj /Fobuild\tests\ /Febuild\tests\pack_tests.exe || exit /b 1
build\tests\pack_tests.exe
exit /b %errorlevel%
