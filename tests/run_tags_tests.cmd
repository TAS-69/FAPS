@echo off
rem The words packs are found by, and one spelling for each (core\tags.h).
setlocal
pushd "%~dp0.." || exit /b 1
call "%~dp0..\tools\vs.cmd" || exit /b 1
if not exist build\tests\tags mkdir build\tests\tags
cl /nologo /std:c++17 /utf-8 /W4 /EHsc /O2 /MT /D_CRT_SECURE_NO_WARNINGS tests\tags_tests.cpp core\lang.cpp core\tags.cpp core\shelf.cpp core\pack.cpp core\json.cpp core\spots.cpp /Fobuild\tests\tags\ /Febuild\tests\tags_tests.exe || exit /b 1
build\tests\tags_tests.exe
exit /b %errorlevel%
