@echo off
rem Hiding the game's HUD on a call laid out as the game's: alone, with another mod routing the same call before or
rem after F.A.P.S, and on a game version without the HUD pass. Each run starts fresh, since a route stays for good.
setlocal
pushd "%~dp0.." || exit /b 1
call "%~dp0..\tools\vs.cmd" || exit /b 1
if not exist build\tests mkdir build\tests
if not exist build\tests\hud mkdir build\tests\hud
ml64 /nologo /c /Fobuild\tests\hud\routes_asm.obj game\routes.asm || exit /b 1
cl /nologo /std:c++17 /utf-8 /W4 /EHsc /O2 /MT /D_CRT_SECURE_NO_WARNINGS tests\hud_tests.cpp core\lang.cpp game\hud.cpp game\routes.cpp build\tests\hud\routes_asm.obj /Fobuild\tests\hud\ /Febuild\tests\hud_tests.exe || exit /b 1
for %%m in (alone faps-first other-first missing) do (
    build\tests\hud_tests.exe %%m || exit /b 1
)
exit /b 0
