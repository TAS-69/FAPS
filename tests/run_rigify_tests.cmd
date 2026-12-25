@echo off
rem Real Rigify exports from Blender: every known pose lands on the right limb. Pass files or folders, or the samples
rem in tests\samples\rigify are used (made by make_rigify.py there).
setlocal
pushd "%~dp0.." || exit /b 1
call "%~dp0..\tools\vs.cmd" || exit /b 1
if not exist build\tests mkdir build\tests
if not exist build\tests\ufbx.obj cl /nologo /O2 /MT /c vendor\ufbx\ufbx.c /Fobuild\tests\ufbx.obj || exit /b 1
cl /nologo /std:c++17 /utf-8 /W4 /EHsc /O2 /MT /D_CRT_SECURE_NO_WARNINGS tests\rigify_tests.cpp core\lang.cpp core\archive.cpp core\rig.cpp core\motion.cpp core\hkx.cpp core\mmd.cpp core\fit.cpp core\spots.cpp build\tests\ufbx.obj /Fobuild\tests\ /Febuild\tests\rigify_tests.exe || exit /b 1
if "%~1"=="" (build\tests\rigify_tests.exe tests\samples\rigify) else (build\tests\rigify_tests.exe %*)
exit /b %errorlevel%
