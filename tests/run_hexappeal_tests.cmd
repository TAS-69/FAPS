@echo off
rem F.A.P.S's hand-offs to Hex Appeal through its APIs, with a stand-in Hex Appeal built beside the test as HexAppeal.asi:
rem a scene's outfit, underwear, outfit change and option, put back at its end, and a crashed session's put back.
setlocal
pushd "%~dp0.." || exit /b 1
call "%~dp0..\tools\vs.cmd" || exit /b 1
if not exist build\tests\hexappeal mkdir build\tests\hexappeal
cl /nologo /std:c++17 /utf-8 /W4 /EHsc /O2 /MT /LD /D_CRT_SECURE_NO_WARNINGS tests\fake_hexappeal.cpp /Fobuild\tests\hexappeal\ /Febuild\tests\hexappeal\HexAppeal.asi || exit /b 1
cl /nologo /std:c++17 /utf-8 /W4 /EHsc /O2 /MT /D_CRT_SECURE_NO_WARNINGS tests\hexappeal_tests.cpp core\lang.cpp game\actions.cpp game\journal.cpp /Fobuild\tests\hexappeal\ /Febuild\tests\hexappeal\hexappeal_tests.exe || exit /b 1
build\tests\hexappeal\hexappeal_tests.exe
exit /b %errorlevel%
