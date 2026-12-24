@echo off
setlocal
if not exist build mkdir build
python tools\icon.py || exit /b 1
rc /nologo /fo build\app.res platform\app.rc || exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /WX /utf-8 /Fo:build\ /Fe:build\Mutantalist.exe platform\windows.cpp build\app.res /link /SUBSYSTEM:WINDOWS /Brepro winmm.lib user32.lib gdi32.lib gdiplus.lib ole32.lib comdlg32.lib shell32.lib || exit /b 1
copy /b /y build\Mutantalist.exe ..\Mutantalist-0.4.0.exe >nul || exit /b 1
certutil -hashfile ..\Mutantalist-0.4.0.exe SHA256
