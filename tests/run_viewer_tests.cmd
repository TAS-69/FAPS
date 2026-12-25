@echo off
rem The first-person viewer's own head: their headgear, and as a trial their head, hidden while the view is theirs and
rem put back when it leaves, changes to another or stops being asked for; nobody else's parts touched; parts a scene or
rem the Outfit panel hold as well handed back to them; and the put-back journal holding each part meanwhile.
rem The exe goes in a folder of its own: the journal is kept beside it.
setlocal
pushd "%~dp0.." || exit /b 1
call "%~dp0..\tools\vs.cmd" || exit /b 1
if not exist build\tests\viewer mkdir build\tests\viewer
cl /nologo /std:c++17 /utf-8 /W4 /EHsc /O2 /MT /D_CRT_SECURE_NO_WARNINGS tests\viewer_tests.cpp core\lang.cpp game\actions.cpp game\journal.cpp /Fobuild\tests\viewer\ /Febuild\tests\viewer\viewer_tests.exe || exit /b 1
build\tests\viewer\viewer_tests.exe
exit /b %errorlevel%
