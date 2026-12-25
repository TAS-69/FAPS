@echo off
rem Keeping close characters drawn while the free camera has the view: the camera route and its lens hook (MinHook, as
rem in the game) on memory laid out as the game's. Alone; with another mod's hook on the lens composer first; on a game
rem version without the composer; with other first bytes in memory than the game's file has (three ways); with a camera
rem description that cannot be reached; and the experiment's [Debug] keys: the switch, the log, the split view and the
rem read-only look at the character records; and a view with a lens of its own. Each run starts fresh, since a hook stays for good. Then what first person
rem asks of the same camera (ride_tests): a view riding a head is not held within reach of where the free camera began,
rem and the stage is told close characters are kept only once keeping is seen to work.
rem The exe goes in a folder of its own: it reads the [Debug] keys from a FAPS.ini it writes beside itself.
setlocal
pushd "%~dp0.." || exit /b 1
call "%~dp0..\tools\vs.cmd" || exit /b 1
if not exist build\tests mkdir build\tests
if not exist build\tests\lens mkdir build\tests\lens
cl /nologo /O2 /MT /W3 /D_CRT_SECURE_NO_WARNINGS /c vendor\minhook\src\buffer.c vendor\minhook\src\hook.c vendor\minhook\src\trampoline.c vendor\minhook\src\hde\hde64.c /Fobuild\tests\lens\ || exit /b 1
cl /nologo /std:c++17 /utf-8 /W4 /EHsc /O2 /MT /D_CRT_SECURE_NO_WARNINGS /Ivendor\minhook\include tests\lens_tests.cpp core\lang.cpp game\camera.cpp build\tests\lens\buffer.obj build\tests\lens\hook.obj build\tests\lens\trampoline.obj build\tests\lens\hde64.obj /Fobuild\tests\lens\ /Febuild\tests\lens\lens_tests.exe || exit /b 1
for %%m in (alone other-first own-lens missing changed changed-start changed-under-jump unreachable keys characters) do (
    build\tests\lens\lens_tests.exe %%m || exit /b 1
)
cl /nologo /std:c++17 /utf-8 /W4 /EHsc /O2 /MT /D_CRT_SECURE_NO_WARNINGS /Ivendor\minhook\include tests\ride_tests.cpp build\tests\lens\camera.obj build\tests\lens\lang.obj build\tests\lens\buffer.obj build\tests\lens\hook.obj build\tests\lens\trampoline.obj build\tests\lens\hde64.obj /Fobuild\tests\lens\ /Febuild\tests\lens\ride_tests.exe || exit /b 1
build\tests\lens\ride_tests.exe || exit /b 1
exit /b 0
