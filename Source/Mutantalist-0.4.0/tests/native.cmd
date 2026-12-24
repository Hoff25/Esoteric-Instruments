@echo off
setlocal
if not exist build mkdir build
if not exist build\import-16.wav python tests\imports.py || exit /b 1
python tests\standalone.py || exit /b 1
for %%i in (core panel regression) do (
    cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /WX /utf-8 /Fo:build\ /Fe:build\%%i.exe tests\%%i.cpp /link winmm.lib user32.lib gdi32.lib gdiplus.lib ole32.lib comdlg32.lib shell32.lib || exit /b 1
    build\%%i.exe || exit /b 1
)
