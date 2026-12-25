@echo off
rem See people.py. run.cmd "<Crimson Desert folder>" [write]
setlocal
pushd "%~dp0..\.." || exit /b 1
call tools\vs.cmd || exit /b 1
if not exist build\people mkdir build\people
cl /nologo /std:c++17 /utf-8 /W4 /EHsc /O2 /MT /D_CRT_SECURE_NO_WARNINGS tools\people\dump.cpp core\archive.cpp core\lang.cpp "/Fobuild\people\\" /Febuild\people\dump.exe >build\people\build.log || (type build\people\build.log & exit /b 1)
if exist build\people\game rmdir /s /q build\people\game
build\people\dump.exe "%~1" build\people\game || exit /b 1
python -I -X utf8 tools\people\people.py build\people\game %2
