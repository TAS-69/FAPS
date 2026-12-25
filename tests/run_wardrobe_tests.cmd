@echo off
rem Held parts: the guard on the game's part switch, against a pretend switch.
setlocal
pushd "%~dp0.." || exit /b 1
call "%~dp0..\tools\vs.cmd" || exit /b 1
if not exist build\tests mkdir build\tests
cl /nologo /std:c++17 /utf-8 /W4 /EHsc /O2 /MT /D_CRT_SECURE_NO_WARNINGS tests\wardrobe_tests.cpp core\lang.cpp game\wardrobe.cpp /Fobuild\tests\ /Febuild\tests\wardrobe_tests.exe || exit /b 1
build\tests\wardrobe_tests.exe
exit /b %errorlevel%
