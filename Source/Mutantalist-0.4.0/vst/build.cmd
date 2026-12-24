@echo off
setlocal
if not defined VST3_SDK exit /b 2
if not exist "%VST3_SDK%\pluginterfaces\vst\ivstcomponent.h" exit /b 2
set "BIN=vst\out\Mutantalist.vst3\Contents\x86_64-win"
if not exist "%BIN%" mkdir "%BIN%"
if not exist "vst\obj" mkdir "vst\obj"
rc /nologo /fo vst\obj\version.res vst\version.rc || exit /b 4
cl /nologo /std:c++17 /EHsc /permissive- /utf-8 /O2 /MT /fp:precise /W4 /WX /external:W0 /external:I"%VST3_SDK%" /DNDEBUG /LD /Fovst\obj\mutant.obj vst\mutant.cpp vst\obj\version.res user32.lib gdi32.lib gdiplus.lib ole32.lib comdlg32.lib shell32.lib /link /Brepro /INCREMENTAL:NO /OPT:REF /OPT:ICF /IMPLIB:vst\obj\mutant.lib /OUT:"%BIN%\Mutantalist.vst3" || exit /b 5
set "STAGE=..\Mutantalist.vst3\Contents\x86_64-win"
if not exist "%STAGE%" mkdir "%STAGE%"
copy /b /y "%BIN%\Mutantalist.vst3" "%STAGE%\Mutantalist.vst3" >nul || exit /b 8
certutil -hashfile "%STAGE%\Mutantalist.vst3" SHA256
exit /b %errorlevel%
