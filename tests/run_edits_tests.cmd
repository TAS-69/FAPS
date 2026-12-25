@echo off
rem What the Studio does to several blocks at once: moving, copying, pasting and splitting them (core\edits.h).
setlocal
pushd "%~dp0.." || exit /b 1
call "%~dp0..\tools\vs.cmd" || exit /b 1
if not exist build\tests\edits mkdir build\tests\edits
if not exist build\tests\ufbx.obj cl /nologo /O2 /MT /c vendor\ufbx\ufbx.c /Fobuild\tests\ufbx.obj || exit /b 1
cl /nologo /std:c++17 /utf-8 /W4 /EHsc /O2 /MT /MP /D_CRT_SECURE_NO_WARNINGS tests\edits_tests.cpp core\lang.cpp core\json.cpp core\pack.cpp core\spots.cpp core\timeline.cpp core\rig.cpp core\motion.cpp core\hkx.cpp core\mmd.cpp core\fit.cpp build\tests\ufbx.obj /Fobuild\tests\edits\ /Febuild\tests\edits_tests.exe || exit /b 1
build\tests\edits_tests.exe build\tests\edits\files
exit /b %errorlevel%
