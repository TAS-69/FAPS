@echo off
rem The swap chain slot shared with other overlays.
setlocal
pushd "%~dp0.." || exit /b 1
call "%~dp0..\tools\vs.cmd" || exit /b 1
if not exist build\tests mkdir build\tests
cl /nologo /std:c++17 /utf-8 /W4 /wd4505 /EHsc /O2 /MT /DNOMINMAX tests\factory_tests.cpp dxgi.lib user32.lib /Fobuild\tests\ /Febuild\tests\factory_tests.exe || exit /b 1
build\tests\factory_tests.exe
exit /b %errorlevel%
