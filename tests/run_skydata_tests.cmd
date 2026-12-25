@echo off
rem Skyrim's data for sounds (core\bsa.h, core\plugin.h, core\skydata.h): archives, plugins' sound records and the
rem data roots around a scene. With no arguments it also checks Skyrim Special Edition's Data when it is installed.
rem Pass .bsa or plugin files, or folders of them, to check those instead; --all reads every archived file, not only
rem the sounds, and --thorough cuts the test files short at every length and damages them thousands of times.
setlocal
pushd "%~dp0.." || exit /b 1
call "%~dp0..\tools\vs.cmd" || exit /b 1
if not exist build\tests\skydata mkdir build\tests\skydata
if not exist build\tests\ufbx.obj cl /nologo /O2 /MT /c vendor\ufbx\ufbx.c /Fobuild\tests\ufbx.obj || exit /b 1
cl /nologo /std:c++17 /utf-8 /W4 /EHsc /O2 /MT /D_CRT_SECURE_NO_WARNINGS tests\skydata_tests.cpp core\lang.cpp core\bsa.cpp core\plugin.cpp core\skydata.cpp build\tests\ufbx.obj /Fobuild\tests\skydata\ /Febuild\tests\skydata_tests.exe || exit /b 1
build\tests\skydata_tests.exe %*
exit /b %errorlevel%
