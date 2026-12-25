@echo off
rem Who is a child and who is grown, read from the installed game, and people no list has (core\census.h).
rem   run_census_tests.cmd [the game's folder]
setlocal
pushd "%~dp0.." || exit /b 1
call "%~dp0..\tools\vs.cmd" || exit /b 1
if not exist build\tests\census mkdir build\tests\census
cl /nologo /c /O2 /MT /W3 /D_CRT_SECURE_NO_WARNINGS vendor\ufbx\ufbx.c /Fobuild\tests\census\ufbx.obj || exit /b 1
cl /nologo /std:c++17 /utf-8 /W4 /EHsc /O2 /MT /MP /D_CRT_SECURE_NO_WARNINGS tests\census_tests.cpp core\census.cpp core\archive.cpp core\fit.cpp core\rig.cpp core\motion.cpp core\lang.cpp core\hkx.cpp core\mmd.cpp core\spots.cpp build\tests\census\ufbx.obj /Fobuild\tests\census\ /Febuild\tests\census_tests.exe || exit /b 1
set "GAME=%~1"
if "%GAME%"=="" if exist "C:\Program Files (x86)\Steam\steamapps\common\Crimson Desert" set "GAME=C:\Program Files (x86)\Steam\steamapps\common\Crimson Desert"
if "%GAME%"=="" (build\tests\census_tests.exe) else (build\tests\census_tests.exe "%GAME%")
exit /b %errorlevel%
