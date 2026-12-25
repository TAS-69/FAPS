@echo off
rem MMD under stress: a long dance, corrupted and truncated files, hostile values and VPD layouts.
setlocal
pushd "%~dp0.." || exit /b 1
call "%~dp0..\tools\vs.cmd" || exit /b 1
if not exist build\tests mkdir build\tests
if not exist build\tests\ufbx.obj cl /nologo /O2 /MT /c vendor\ufbx\ufbx.c /Fobuild\tests\ufbx.obj || exit /b 1
cl /nologo /std:c++17 /utf-8 /W4 /EHsc /O2 /MT /D_CRT_SECURE_NO_WARNINGS tests\mmd_stress_tests.cpp core\lang.cpp core\mmd.cpp core\motion.cpp core\hkx.cpp core\rig.cpp core\archive.cpp core\pack.cpp core\json.cpp core\spots.cpp build\tests\ufbx.obj /Fobuild\tests\ /Febuild\tests\mmd_stress_tests.exe || exit /b 1
build\tests\mmd_stress_tests.exe
exit /b %errorlevel%
