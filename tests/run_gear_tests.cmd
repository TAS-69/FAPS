@echo off
rem The full-gear toggle on F.A.P.S's own wardrobe and journal, against a pretend game's part switch and a stand-in Hex Appeal.
setlocal
pushd "%~dp0.." || exit /b 1
call "%~dp0..\tools\vs.cmd" || exit /b 1
if not exist build\tests\gear mkdir build\tests\gear
cl /nologo /std:c++17 /utf-8 /W4 /EHsc /O2 /MT /LD /D_CRT_SECURE_NO_WARNINGS tests\fake_hexappeal.cpp /Fobuild\tests\gear\ /Febuild\tests\gear\HexAppeal.asi || exit /b 1
cl /nologo /std:c++17 /utf-8 /W4 /EHsc /O2 /MT /D_CRT_SECURE_NO_WARNINGS tests\gear_tests.cpp core\lang.cpp game\actions.cpp game\journal.cpp game\wardrobe.cpp /Fobuild\tests\gear\ /Febuild\tests\gear\gear_tests.exe || exit /b 1
build\tests\gear\gear_tests.exe || exit /b 1
rem A start of its own: the journal reads its file once.
build\tests\gear\gear_tests.exe crashed
exit /b %errorlevel%
