@echo off
rem Fits the sample animations to the installed game's skeletons. Pass folders or files to test your own.
setlocal
pushd "%~dp0.." || exit /b 1
call "%~dp0..\tools\vs.cmd" || exit /b 1
if not exist build\tests mkdir build\tests
if not exist build\tests\ufbx.obj cl /nologo /O2 /MT /c vendor\ufbx\ufbx.c /Fobuild\tests\ufbx.obj || exit /b 1
cl /nologo /std:c++17 /utf-8 /W4 /EHsc /O2 /MT /D_CRT_SECURE_NO_WARNINGS tests\fit_tests.cpp core\lang.cpp core\archive.cpp core\rig.cpp core\motion.cpp core\hkx.cpp core\mmd.cpp core\fit.cpp core\spots.cpp build\tests\ufbx.obj /Fobuild\tests\ /Febuild\tests\fit_tests.exe || exit /b 1
set "GAME=%ProgramFiles(x86)%\Steam\steamapps\common\Crimson Desert"
build\tests\fit_tests.exe "%GAME%" %*
exit /b %errorlevel%
