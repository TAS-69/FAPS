@echo off
rem Checks that every game address still resolves on the installed Crimson Desert.
setlocal
pushd "%~dp0.." || exit /b 1
call "%~dp0..\tools\vs.cmd" || exit /b 1
if not exist build\tests mkdir build\tests
cl /nologo /std:c++17 /utf-8 /W4 /EHsc /O2 /MT /D_CRT_SECURE_NO_WARNINGS tests\address_check.cpp core\lang.cpp game\addresses.cpp /Fobuild\tests\ /Febuild\tests\address_check.exe || exit /b 1
build\tests\address_check.exe "%ProgramFiles(x86)%\Steam\steamapps\common\Crimson Desert\bin64\CrimsonDesert.exe"
exit /b %errorlevel%
