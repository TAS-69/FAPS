@echo off
rem The first-person view's arithmetic (core\pov.h), without the game: the eye on the head and its offsets, the head's
rem turn carried into the view with head tracking and a level horizon without, the look's limits on the head, the mouse,
rem recentring, the floor, easing at any frame rate and a head that cuts, a head turning right round without a jump of
rem the view, a level look under a head that folds or rolls right over, a level look that turns with the head, heads
rem lying down, what is not a number refused, a view to start from on the same head and on another's, and a long run of
rem anything at all.
setlocal
pushd "%~dp0.." || exit /b 1
call "%~dp0..\tools\vs.cmd" || exit /b 1
if not exist build\tests mkdir build\tests
if not exist build\tests\pov mkdir build\tests\pov
cl /nologo /std:c++17 /utf-8 /W4 /EHsc /O2 /MT /D_CRT_SECURE_NO_WARNINGS tests\pov_tests.cpp core\lang.cpp core\pov.cpp /Fobuild\tests\pov\ /Febuild\tests\pov_tests.exe || exit /b 1
build\tests\pov_tests.exe
exit /b %errorlevel%
