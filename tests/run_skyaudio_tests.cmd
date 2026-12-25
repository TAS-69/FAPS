@echo off
rem Skyrim's sounds made playable (core\skyaudio.h). Pass .xwm, .fuz, .wav or .mp3 files or folders to convert them as well.
setlocal
pushd "%~dp0.." || exit /b 1
call "%~dp0..\tools\vs.cmd" || exit /b 1
if not exist build\tests\skyaudio mkdir build\tests\skyaudio
cl /nologo /std:c++17 /utf-8 /W4 /EHsc /O2 /MT /D_CRT_SECURE_NO_WARNINGS tests\skyaudio_tests.cpp core\lang.cpp core\skyaudio.cpp /Fobuild\tests\skyaudio\ /Febuild\tests\skyaudio_tests.exe || exit /b 1
build\tests\skyaudio_tests.exe %*
exit /b %errorlevel%
