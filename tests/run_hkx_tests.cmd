@echo off
rem Skyrim animations (.hkx). Pass .hkx files or folders of your own to import every one of them as well.
setlocal
pushd "%~dp0.." || exit /b 1
call "%~dp0..\tools\vs.cmd" || exit /b 1
if not exist build\tests mkdir build\tests
if not exist build\tests\ufbx.obj cl /nologo /O2 /MT /c vendor\ufbx\ufbx.c /Fobuild\tests\ufbx.obj || exit /b 1
cl /nologo /std:c++17 /utf-8 /W4 /EHsc /O2 /MT /D_CRT_SECURE_NO_WARNINGS tests\hkx_tests.cpp core\lang.cpp core\hkx.cpp core\skyrim.cpp core\json.cpp core\motion.cpp core\mmd.cpp core\rig.cpp core\archive.cpp build\tests\ufbx.obj /Fobuild\tests\ /Febuild\tests\hkx_tests.exe || exit /b 1
build\tests\hkx_tests.exe %*
exit /b %errorlevel%
