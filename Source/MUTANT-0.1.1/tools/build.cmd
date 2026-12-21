@echo off
python tools/prepare.py || exit /b 1
python tools/icon.py || exit /b 1
rc /nologo /fo build\app.res platform\app.rc || exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /WX /utf-8 /Fo:build\ /Fe:build\Mutant.exe platform\windows.cpp build\app.res /link /SUBSYSTEM:WINDOWS /Brepro winmm.lib user32.lib gdi32.lib gdiplus.lib ole32.lib || exit /b 1
copy /y build\Mutant.exe playtests\2026-12-21-WT-AM\Mutant.exe || exit /b 1
copy /y build\Mutant.html playtests\2026-12-21-WT-AM\Mutant.html || exit /b 1

