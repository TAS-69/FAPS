@echo off
rem Who may take which part, the casts a player keeps, and that no child is ever in one (core\cast.h).
setlocal
pushd "%~dp0.." || exit /b 1
call "%~dp0..\tools\vs.cmd" || exit /b 1
if not exist build\tests\cast mkdir build\tests\cast
cl /nologo /std:c++17 /utf-8 /W4 /EHsc /O2 /MT /D_CRT_SECURE_NO_WARNINGS tests\cast_tests.cpp core\lang.cpp core\cast.cpp core\tags.cpp core\shelf.cpp core\pack.cpp core\json.cpp core\spots.cpp core\rig.cpp /Fobuild\tests\cast\ /Febuild\tests\cast_tests.exe || exit /b 1
build\tests\cast_tests.exe game\world.cpp
exit /b %errorlevel%
