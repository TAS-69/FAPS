@echo off
rem The player's own say on their packs, kept for each by its id (core\shelf.h).
setlocal
pushd "%~dp0.." || exit /b 1
call "%~dp0..\tools\vs.cmd" || exit /b 1
if not exist build\tests\shelf mkdir build\tests\shelf
cl /nologo /std:c++17 /utf-8 /W4 /EHsc /O2 /MT /D_CRT_SECURE_NO_WARNINGS tests\shelf_tests.cpp core\lang.cpp core\shelf.cpp core\json.cpp /Fobuild\tests\shelf\ /Febuild\tests\shelf_tests.exe || exit /b 1
build\tests\shelf_tests.exe
exit /b %errorlevel%
