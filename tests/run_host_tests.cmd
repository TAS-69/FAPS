@echo off
rem FAPS.asi in a process that isn't the game (the game's crash reporter loads every .asi too): no SDK, thread or file.
rem Pass another FAPS.asi to check it instead of the one just built.
setlocal
pushd "%~dp0.." || exit /b 1
call "%~dp0..\tools\vs.cmd" || exit /b 1
if not exist build\tests mkdir build\tests
if not exist build\tests\host mkdir build\tests\host
cl /nologo /std:c++17 /utf-8 /W4 /EHsc /O2 /MT tests\host_tests.cpp /Fobuild\tests\host\ /Febuild\tests\host_tests.exe || exit /b 1
set "ASI=%~1"
if "%ASI%"=="" set "ASI=build\FAPS.asi"
build\tests\host_tests.exe "%ASI%" build\tests\host\bin64
exit /b %errorlevel%
