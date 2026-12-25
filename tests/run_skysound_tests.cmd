@echo off
rem The sounds worked out for an imported Skyrim scene (core\skysound.h): beats, stage plans, effect and voice choice,
rem OSoundtracks songs, and OStim and SexLab sound folders made for the test (damaged ones too). To check real files as
rem well, pass --sexlab <a Data folder with SexLab's sounds>, --ostim <OStim Standalone's Data folder> and/or
rem --library <the folder of packs, such as "Skyrim packs for FAPS">.
setlocal
pushd "%~dp0.." || exit /b 1
call "%~dp0..\tools\vs.cmd" || exit /b 1
if not exist build\tests\skysound mkdir build\tests\skysound
if not exist build\tests\ufbx.obj cl /nologo /O2 /MT /c vendor\ufbx\ufbx.c /Fobuild\tests\ufbx.obj || exit /b 1
cl /nologo /std:c++17 /utf-8 /W4 /EHsc /O2 /MT /D_CRT_SECURE_NO_WARNINGS tests\skysound_tests.cpp core\lang.cpp core\skysound.cpp core\skyaudio.cpp core\json.cpp core\bsa.cpp core\plugin.cpp core\skydata.cpp build\tests\ufbx.obj /Fobuild\tests\skysound\ /Febuild\tests\skysound_tests.exe || exit /b 1
build\tests\skysound_tests.exe %*
exit /b %errorlevel%
