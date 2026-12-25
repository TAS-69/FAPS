@echo off
rem Animations as Blender exports them, and a few written by hand, each read as it was posed: the samples in
rem tests\samples\import (their making is in the README there). Pass a folder of the same files to read those instead.
setlocal
pushd "%~dp0.." || exit /b 1
call "%~dp0..\tools\vs.cmd" || exit /b 1
if not exist build\tests mkdir build\tests
if not exist build\tests\import mkdir build\tests\import
if not exist build\tests\ufbx.obj cl /nologo /O2 /MT /c vendor\ufbx\ufbx.c /Fobuild\tests\ufbx.obj || exit /b 1
cl /nologo /std:c++17 /utf-8 /W4 /EHsc /O2 /MT /MP /D_CRT_SECURE_NO_WARNINGS tests\import_tests.cpp core\lang.cpp core\rig.cpp core\motion.cpp core\hkx.cpp core\mmd.cpp build\tests\ufbx.obj /Fobuild\tests\import\ /Febuild\tests\import_tests.exe || exit /b 1
if "%~1"=="" (build\tests\import_tests.exe tests\samples\import) else (build\tests\import_tests.exe %*)
exit /b %errorlevel%
