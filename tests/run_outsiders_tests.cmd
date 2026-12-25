@echo off
rem Other mods touching F.A.P.S: a stand-in mod (PackPatcher.asi) rewriting a pack as it loads and later, Settings.ini and
rem another file; another program writing while the "game" runs and between sessions; F.A.P.S's own code patched; one of
rem its hooks taken over; the SDK used. Each run of the test is a session, and its folder stands in for bin64.
setlocal
pushd "%~dp0.." || exit /b 1
call "%~dp0..\tools\vs.cmd" || exit /b 1
set "OUT=build\tests\outsiders"
if not exist build\tests mkdir build\tests
if not exist %OUT%\bin64 mkdir %OUT%\bin64
if not exist build\tests\ufbx.obj cl /nologo /O2 /MT /c vendor\ufbx\ufbx.c /Fobuild\tests\ufbx.obj || exit /b 1
cl /nologo /std:c++17 /utf-8 /W4 /EHsc /O2 /MD /LD tests\fake_packpatcher.cpp /Fo%OUT%\ /Fe%OUT%\bin64\PackPatcher.asi || exit /b 1
cl /nologo /std:c++17 /utf-8 /W4 /EHsc /O2 /MT /MP /D_CRT_SECURE_NO_WARNINGS tests\outsiders_tests.cpp core\lang.cpp game\outsiders.cpp core\changes.cpp core\json.cpp core\pack.cpp core\spots.cpp core\timeline.cpp core\rig.cpp core\motion.cpp core\hkx.cpp core\mmd.cpp core\fit.cpp build\tests\ufbx.obj /Fo%OUT%\ /Fe%OUT%\bin64\outsiders_tests.exe || exit /b 1
for %%m in (first outside-between second nowatch iv) do (
    %OUT%\bin64\outsiders_tests.exe %%m || exit /b 1
)
exit /b 0
