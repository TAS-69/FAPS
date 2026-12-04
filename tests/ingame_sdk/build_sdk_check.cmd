@echo off
rem Builds the in-game SDK check (FAPS-SDK-Check.asi) and its DMM package, build\FAPS-SDK-Check.zip. A test tool:
rem install it beside FAPS, press numpad . (Decimal) in the game, read FAPS-SDK-Check.log in bin64; remove it afterwards.
setlocal
pushd "%~dp0..\.." || exit /b 1
call tools\vs.cmd || exit /b 1
if not exist build\sdkcheck mkdir build\sdkcheck
cl /nologo /std:c++17 /utf-8 /W4 /EHsc /O2 /MT /LD /DUNICODE /D_UNICODE tests\ingame_sdk\sdk_check.cpp /Fobuild\sdkcheck\ /Febuild\sdkcheck\FAPS-SDK-Check.dll /link user32.lib || exit /b 1
copy /y build\sdkcheck\FAPS-SDK-Check.dll build\sdkcheck\FAPS-SDK-Check.asi >nul || exit /b 1
python -c "import json,zipfile; z=zipfile.ZipFile(r'build\FAPS-SDK-Check.zip','w',zipfile.ZIP_DEFLATED); z.writestr('mod.json', json.dumps({'modinfo': {'title': 'FAPS SDK Check', 'version': '1.2', 'author': 'TAS-69', 'description': 'Test tool for FAPS: numpad . (Decimal) drives every SDK 2 call in game and writes FAPS-SDK-Check.log. Not needed to play.'}}, indent=2)); z.write(r'build\sdkcheck\FAPS-SDK-Check.asi', 'FAPS-SDK-Check/FAPS-SDK-Check.asi'); z.close(); print('Wrote build\\FAPS-SDK-Check.zip')" || exit /b 1
popd
exit /b 0
