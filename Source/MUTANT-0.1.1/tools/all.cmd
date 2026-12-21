@echo off
where cl || exit /b 1
cl 2>&1 | findstr "Version"
certutil -hashfile data\voices.pcm SHA256 || exit /b 1
python tools\bank.py --check --export || exit /b 1
call tools\build.cmd || exit /b 1
call tools\avr.cmd || exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /WX /utf-8 /Fo:build\ /Fe:build\engine.exe tests\engine.cpp || exit /b 1
build\engine.exe || exit /b 1
node tests\listening.cjs || exit /b 1
node tests\parity.cjs || exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /WX /utf-8 /Fo:build\ /Fe:build\adapter.exe tests\adapter.cpp /link winmm.lib user32.lib gdi32.lib gdiplus.lib ole32.lib || exit /b 1
build\adapter.exe || exit /b 1
python tests\standalone.py || exit /b 1
node tests\web.cjs || exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /WX /utf-8 /Fo:build\ /Fe:build\demo.exe tests\demo.cpp || exit /b 1
build\demo.exe || exit /b 1
python tests\wav.py || exit /b 1
certutil -hashfile playtests\2026-12-21-WT-AM\Mutant.exe SHA256 || exit /b 1
certutil -hashfile playtests\2026-12-21-WT-AM\Mutant.html SHA256 || exit /b 1
certutil -hashfile "playtests\2026-12-21-WT-AM\Mutant - 150 BPM.wav" SHA256 || exit /b 1
certutil -hashfile "playtests\2026-12-21-WT-AM\Nine original waves.wav" SHA256 || exit /b 1

