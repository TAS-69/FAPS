@echo off
rem The Studio's timeline dragged by the mouse (tests\studio_drag_tests.cpp), without the game.
rem It has a folder of its own: its settings and library lie beside it, and ui_preview.exe keeps its own in build\tests.
setlocal
pushd "%~dp0.." || exit /b 1
call "%~dp0..\tools\vs.cmd" || exit /b 1
if not exist build\tests\studiodrag mkdir build\tests\studiodrag
if not exist build\tests\ufbx.obj cl /nologo /O2 /MT /c vendor\ufbx\ufbx.c /Fobuild\tests\ufbx.obj || exit /b 1
rc /nologo /fo build\tests\studiodrag\art.res ui\art\art.rc || exit /b 1
rc /nologo /fo build\tests\studiodrag\lang.res lang\lang.rc || exit /b 1
cl /nologo /std:c++17 /utf-8 /W3 /EHsc /O2 /MT /MP /DIMGUI_ENABLE_TEST_ENGINE /DUNICODE /D_UNICODE /D_CRT_SECURE_NO_WARNINGS /Ivendor\imgui /Ivendor\imgui\backends tests\studio_drag_tests.cpp core\lang.cpp ui\menu.cpp ui\library_panel.cpp ui\cast_panel.cpp core\catalogue.cpp core\cast.cpp core\tags.cpp ui\builder.cpp ui\skin.cpp game\triggers.cpp game\language.cpp game\compat.cpp game\outsiders.cpp core\changes.cpp core\folders.cpp core\shelf.cpp core\sim.cpp game\library.cpp core\json.cpp core\pack.cpp core\spots.cpp core\holds.cpp core\timeline.cpp core\tuning.cpp core\rig.cpp core\motion.cpp core\hkx.cpp core\skyrim.cpp core\bsa.cpp core\plugin.cpp core\skydata.cpp core\skyaudio.cpp core\skysound.cpp core\mmd.cpp core\fit.cpp vendor\imgui\imgui.cpp vendor\imgui\imgui_draw.cpp vendor\imgui\imgui_tables.cpp vendor\imgui\imgui_widgets.cpp build\tests\ufbx.obj /Fobuild\tests\studiodrag\ /Febuild\tests\studiodrag\studio_drag_tests.exe /link build\tests\studiodrag\art.res build\tests\studiodrag\lang.res user32.lib ole32.lib || exit /b 1
build\tests\studiodrag\studio_drag_tests.exe build\tests\studiodrag\out drags
exit /b %errorlevel%
