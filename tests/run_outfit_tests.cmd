@echo off
rem The Outfit panel's changes against a game that shows a character's weapons again by itself.
setlocal
pushd "%~dp0.." || exit /b 1
call "%~dp0..\tools\vs.cmd" || exit /b 1
if not exist build\tests\outfit mkdir build\tests\outfit
cl /nologo /std:c++17 /utf-8 /W4 /EHsc /O2 /MT /D_CRT_SECURE_NO_WARNINGS tests\outfit_tests.cpp core\lang.cpp game\actions.cpp game\journal.cpp /Fobuild\tests\outfit\ /Febuild\tests\outfit\outfit_tests.exe || exit /b 1
build\tests\outfit\outfit_tests.exe
exit /b %errorlevel%
