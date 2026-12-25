@echo off
rem F.A.P.S's keys (game\keys.h): the keys an action may have and what Settings says with Num Lock off, reading them
rem from Settings.ini and FAPS.ini, a key set in Settings kept and set back, two actions swapping, a key set by hand in
rem FAPS.ini kept through updates, what reading settled kept too, and waiting for a key with numpad Enter told from
rem Enter and keys held from another program left alone. The sixth key, Camera: its own key, what it steps through
rem (the free camera, then each role's eyes), and when it and the middle click do anything. Then the emergency key:
rem when it is on, what retires it, what keeps it on or brings it back, the files switching it off or moving it, and
rem what it says.
setlocal
pushd "%~dp0.." || exit /b 1
call "%~dp0..\tools\vs.cmd" || exit /b 1
if not exist build\tests\keys mkdir build\tests\keys
cl /nologo /std:c++17 /utf-8 /W4 /EHsc /O2 /MT /D_CRT_SECURE_NO_WARNINGS tests\keys_tests.cpp core\lang.cpp /Fobuild\tests\keys\ /Febuild\tests\keys_tests.exe /link user32.lib || exit /b 1
build\tests\keys_tests.exe build\tests\keys
exit /b %errorlevel%
