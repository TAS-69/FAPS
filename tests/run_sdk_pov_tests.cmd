@echo off
rem First person's settings and its camera value through the SDK, from plain C, against the built FAPS.asi: the new
rem settings by name with their ranges, listed after every one that was there before, kept to their ranges. And the
rem three that correct MMD cameras, listed just before them, and exact alignment and looping, just before those.
setlocal
pushd "%~dp0.." || exit /b 1
call "%~dp0..\tools\vs.cmd" || exit /b 1
if not exist build\tests\sdkpov mkdir build\tests\sdkpov
cl /nologo /W4 /O2 /MT /DUNICODE /D_UNICODE tests\sdk_pov_tests.c /Fobuild\tests\sdkpov\ /Febuild\tests\sdkpov\sdk_pov_tests.exe || exit /b 1
rem Run inside a folder of its own: outside the game, FAPS keeps what it writes where it runs, and a Settings. key
rem changed here is saved beside the exe.
pushd build\tests\sdkpov || exit /b 1
rem Outside the game the SDK answers no one (tests\run_host_tests.cmd); this test drives the table, so it asks to be answered.
set "FAPS_SDK_OUTSIDE_GAME_FOR_TESTS=1"
.\sdk_pov_tests.exe ..\..\FAPS.asi
set result=%errorlevel%
popd
exit /b %result%
