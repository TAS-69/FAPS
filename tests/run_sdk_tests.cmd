@echo off
rem The SDK from plain C, against the built FAPS.asi.
setlocal
pushd "%~dp0.." || exit /b 1
call "%~dp0..\tools\vs.cmd" || exit /b 1
if not exist build\tests mkdir build\tests
cl /nologo /W4 /O2 /MT /DUNICODE /D_UNICODE tests\sdk_tests.c /Fobuild\tests\ /Febuild\tests\sdk_tests.exe || exit /b 1
rem The examples compile against the header, as another mod would build them.
cl /nologo /W4 /c /DUNICODE /D_UNICODE sdk\examples\live_hold.c /Fobuild\tests\ || exit /b 1
cl /nologo /W4 /c /DUNICODE /D_UNICODE sdk\examples\follow_camera.c /Fobuild\tests\ || exit /b 1
cl /nologo /W4 /c /DUNICODE /D_UNICODE sdk\examples\walk_along.c /Fobuild\tests\ || exit /b 1
rem Run inside build\tests: outside the game, FAPS keeps what it writes (a test body's Bodies.json) where it runs.
pushd build\tests || exit /b 1
rem Outside the game the SDK answers no one (tests\run_host_tests.cmd); this test drives the table, so it asks to be answered.
set "FAPS_SDK_OUTSIDE_GAME_FOR_TESTS=1"
.\sdk_tests.exe ..\FAPS.asi
set result=%errorlevel%
popd
exit /b %result%
