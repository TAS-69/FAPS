@echo off
rem How each kind of animation plays (Settings > Advanced > Animation): as made the very same pack, each setting as it says.
setlocal
pushd "%~dp0.." || exit /b 1
call "%~dp0..\tools\vs.cmd" || exit /b 1
if not exist build\tests mkdir build\tests
if not exist build\tests\tuning mkdir build\tests\tuning
if not exist build\tests\ufbx.obj cl /nologo /O2 /MT /c vendor\ufbx\ufbx.c /Fobuild\tests\ufbx.obj || exit /b 1
cl /nologo /std:c++17 /utf-8 /W4 /EHsc /O2 /MT /MP /D_CRT_SECURE_NO_WARNINGS tests\tuning_tests.cpp core\lang.cpp core\tuning.cpp core\json.cpp core\pack.cpp core\spots.cpp core\timeline.cpp core\rig.cpp core\motion.cpp core\hkx.cpp core\mmd.cpp core\fit.cpp build\tests\ufbx.obj /Fobuild\tests\tuning\ /Febuild\tests\tuning_tests.exe || exit /b 1
build\tests\tuning_tests.exe
exit /b %errorlevel%
