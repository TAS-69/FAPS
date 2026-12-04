@echo off
rem Builds hdrshot.exe: HDR-correct screenshots. "hdrshot --game out.png" captures the game window alone (Windows.Graphics.Capture,
rem FP16 scRGB, mapped to SDR with Windows' SDR white level); "hdrshot out.png [x y w h]" the primary monitor as composed.
setlocal
pushd "%~dp0" || exit /b 1
call "%~dp0..\vs.cmd" || exit /b 1
cl /nologo /std:c++20 /EHsc /O2 /W3 /permissive- hdrshot.cpp /Fe:hdrshot.exe || exit /b 1
del hdrshot.obj 2>nul
popd
