@echo off
rem The library sorted, filtered and searched (core\catalogue.h).
setlocal
pushd "%~dp0.." || exit /b 1
call "%~dp0..\tools\vs.cmd" || exit /b 1
if not exist build\tests\catalogue mkdir build\tests\catalogue
cl /nologo /std:c++17 /utf-8 /W4 /EHsc /O2 /MT /D_CRT_SECURE_NO_WARNINGS tests\catalogue_tests.cpp core\lang.cpp core\catalogue.cpp core\cast.cpp core\tags.cpp core\shelf.cpp core\pack.cpp core\json.cpp core\spots.cpp /Fobuild\tests\catalogue\ /Febuild\tests\catalogue_tests.exe || exit /b 1
build\tests\catalogue_tests.exe
exit /b %errorlevel%
