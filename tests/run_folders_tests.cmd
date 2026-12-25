@echo off
rem The player's own folders for their packs (core\folders.h).
setlocal
pushd "%~dp0.." || exit /b 1
call "%~dp0..\tools\vs.cmd" || exit /b 1
if not exist build\tests\folders mkdir build\tests\folders
cl /nologo /std:c++17 /utf-8 /W4 /EHsc /O2 /MT /D_CRT_SECURE_NO_WARNINGS tests\folders_tests.cpp core\lang.cpp core\folders.cpp core\json.cpp /Fobuild\tests\folders\ /Febuild\tests\folders_tests.exe || exit /b 1
build\tests\folders_tests.exe
exit /b %errorlevel%
