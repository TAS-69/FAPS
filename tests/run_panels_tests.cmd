@echo off
rem The Play window's library and cast panels (ui\library_panel.h, ui\cast_panel.h), driven by a mouse and keys without the
rem game. Twice: the second time is another day, to see what is remembered.
setlocal
pushd "%~dp0.." || exit /b 1
call "%~dp0..\tools\vs.cmd" || exit /b 1
if not exist build\tests\panels mkdir build\tests\panels
cl /nologo /std:c++17 /utf-8 /W4 /EHsc /O2 /MT /MP /DUNICODE /D_UNICODE /D_CRT_SECURE_NO_WARNINGS /external:I vendor\imgui /external:W0 tests\panels_tests.cpp core\lang.cpp ui\library_panel.cpp ui\cast_panel.cpp ui\skin.cpp core\catalogue.cpp core\cast.cpp core\tags.cpp core\shelf.cpp core\folders.cpp core\pack.cpp core\json.cpp core\spots.cpp core\rig.cpp vendor\imgui\imgui.cpp vendor\imgui\imgui_draw.cpp vendor\imgui\imgui_tables.cpp vendor\imgui\imgui_widgets.cpp /Fobuild\tests\panels\ /Febuild\tests\panels\panels_tests.exe /link user32.lib ole32.lib || exit /b 1
build\tests\panels\panels_tests.exe || exit /b 1
build\tests\panels\panels_tests.exe again
exit /b %errorlevel%
