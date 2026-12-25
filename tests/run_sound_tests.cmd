@echo off
rem The sound time stretcher, offline.
setlocal
pushd "%~dp0.." || exit /b 1
call "%~dp0..\tools\vs.cmd" || exit /b 1
if not exist build\tests\sound mkdir build\tests\sound
cl /nologo /std:c++17 /utf-8 /W4 /EHsc /O2 /MT /D_CRT_SECURE_NO_WARNINGS tests\sound_tests.cpp core\lang.cpp game\sound.cpp /Fobuild\tests\sound\ /Febuild\tests\sound_tests.exe mfplat.lib mfreadwrite.lib mfuuid.lib xaudio2.lib ole32.lib || exit /b 1
build\tests\sound_tests.exe
exit /b %errorlevel%
