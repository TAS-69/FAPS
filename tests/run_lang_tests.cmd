@echo off
rem The windows' languages: the .po reader, what is refused, labels and numbers, what the game and Steam say, and the tables
rem that ship (core\lang.h, game\language.h, lang\*.po). tools\strings.py looks over the strings in the source.
setlocal
pushd "%~dp0.." || exit /b 1
call "%~dp0..\tools\vs.cmd" || exit /b 1
if not exist build\tests\lang mkdir build\tests\lang
python tools\strings.py check || exit /b 1
rc /nologo /fo build\tests\lang\lang.res lang\lang.rc || exit /b 1
cl /nologo /std:c++17 /utf-8 /W4 /WX /EHsc /O2 /MT /DUNICODE /D_UNICODE /D_CRT_SECURE_NO_WARNINGS tests\lang_tests.cpp core\lang.cpp game\language.cpp build\tests\lang\lang.res user32.lib /Fobuild\tests\lang\ /Febuild\tests\lang\lang_tests.exe || exit /b 1
build\tests\lang\lang_tests.exe
exit /b %errorlevel%
