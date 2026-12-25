@echo off
rem Dragging on the Studio's timeline: where a block, an edge or the playhead lands (core\timedrag.h).
setlocal
pushd "%~dp0.." || exit /b 1
call "%~dp0..\tools\vs.cmd" || exit /b 1
if not exist build\tests\timedrag mkdir build\tests\timedrag
cl /nologo /std:c++17 /utf-8 /W4 /EHsc /O2 /MT /D_CRT_SECURE_NO_WARNINGS tests\timedrag_tests.cpp core\lang.cpp /Fobuild\tests\timedrag\ /Febuild\tests\timedrag_tests.exe || exit /b 1
build\tests\timedrag_tests.exe
exit /b %errorlevel%
