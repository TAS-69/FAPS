@echo off
rem Builds FAPS.asi, runs the offline tests and writes the DMM package. Run it from any prompt.
rem   build.cmd            a dev build: carries the dev number from version.h, package FAPS-<dev>-dev.zip
rem   build.cmd notests    the same without the offline tests, for a quick look
rem   build.cmd release    the release build: carries the release number, runs every test, package FAPS-<release>.zip
setlocal EnableExtensions
pushd "%~dp0" || exit /b 1
set "RELEASE="
set "NOTESTS="
for %%a in (%*) do (
    if /i "%%~a"=="release" set "RELEASE=1"
    if /i "%%~a"=="notests" set "NOTESTS=1"
)
set "KIND="
set "PACKAGE="
if defined RELEASE (
    if defined NOTESTS (echo A release build runs every test, so release and notests do not go together.& goto fail)
    set "KIND=/DFAPS_RELEASE"
    set "PACKAGE=--release"
)
call tools\vs.cmd || goto fail
if not exist build\obj mkdir build\obj

set "COMMON=/nologo /O2 /MT /DUNICODE /D_UNICODE /D_CRT_SECURE_NO_WARNINGS %KIND%"
set "INCLUDES=/Ivendor\minhook\include /Ivendor\imgui /Ivendor\imgui\backends"

ml64 /nologo /c /Fobuild\obj\routes_asm.obj game\routes.asm || goto fail
if not exist build\obj\ufbx.obj cl %COMMON% /W3 %INCLUDES% /c vendor\minhook\src\buffer.c vendor\minhook\src\hook.c vendor\minhook\src\trampoline.c vendor\minhook\src\hde\hde64.c vendor\ufbx\ufbx.c /Fobuild\obj\ || goto fail
cl %COMMON% /std:c++17 /utf-8 /W3 /EHsc %INCLUDES% /c overlay\hooks\dx12_hook.cpp overlay\hooks\input.cpp overlay\hooks\xinput_hook.cpp overlay\hooks\farhook.cpp overlay\gui\imgui_impl_dx12.cpp vendor\imgui\imgui.cpp vendor\imgui\imgui_draw.cpp vendor\imgui\imgui_tables.cpp vendor\imgui\imgui_widgets.cpp vendor\imgui\backends\imgui_impl_win32.cpp /MP /Fobuild\obj\ || goto fail
cl %COMMON% /std:c++17 /utf-8 /W4 /EHsc %INCLUDES% /MP /c main.cpp api.cpp core\archive.cpp core\json.cpp core\rig.cpp core\motion.cpp core\hkx.cpp core\skyrim.cpp core\mmd.cpp core\fit.cpp core\sim.cpp core\pack.cpp core\changes.cpp core\folders.cpp core\spots.cpp core\holds.cpp core\timeline.cpp core\tuning.cpp game\addresses.cpp game\routes.cpp game\world.cpp game\pose.cpp game\sound.cpp game\actions.cpp game\journal.cpp game\compat.cpp game\wardrobe.cpp game\camera.cpp game\director.cpp game\hud.cpp game\outsiders.cpp game\watch.cpp game\objects.cpp game\stage.cpp game\library.cpp game\triggers.cpp ui\menu.cpp ui\builder.cpp ui\skin.cpp /Fobuild\obj\ || goto fail
rc /nologo /fo build\obj\art.res ui\art\art.rc || goto fail
python tools\version.py rc build\obj\version.rc %PACKAGE% || goto fail
rc /nologo /fo build\obj\version.res build\obj\version.rc || goto fail
link /nologo /DLL /MACHINE:X64 /OUT:build\FAPS.asi build\obj\*.obj build\obj\art.res build\obj\version.res user32.lib gdi32.lib dwmapi.lib d3d12.lib dxgi.lib d3dcompiler.lib shlwapi.lib ole32.lib uuid.lib mfplat.lib mfreadwrite.lib mfuuid.lib xaudio2.lib || goto fail

if defined NOTESTS goto package
call tests\run_host_tests.cmd || goto fail
call tests\run_pack_tests.cmd || goto fail
call tests\run_sound_tests.cmd || goto fail
call tests\run_fit_tests.cmd tests\samples || goto fail
call tests\run_rigify_tests.cmd || goto fail
call tests\run_mmd_tests.cmd || goto fail
call tests\run_mmd_stress_tests.cmd || goto fail
call tests\run_hkx_tests.cmd || goto fail
call tests\run_sim_tests.cmd || goto fail
call tests\run_stage_tests.cmd || goto fail
call tests\run_mmd_stage_tests.cmd || goto fail
call tests\run_pose_tests.cmd || goto fail
call tests\run_hud_tests.cmd || goto fail
call tests\run_hexappeal_tests.cmd || goto fail
call tests\run_wardrobe_tests.cmd || goto fail
call tests\run_outfit_tests.cmd || goto fail
call tests\run_factory_tests.cmd || goto fail
call tests\run_sdk_tests.cmd || goto fail
call tests\run_sdk4_tests.cmd || goto fail
call tests\run_holdhands_tests.cmd || goto fail
call tests\run_tuning_tests.cmd || goto fail
call tests\run_folders_tests.cmd || goto fail
call tests\run_outsiders_tests.cmd || goto fail
call tests\run_address_check.cmd || goto fail
:package
python package.py %PACKAGE% || goto fail
exit /b 0
:fail
echo Build failed.
exit /b 1
