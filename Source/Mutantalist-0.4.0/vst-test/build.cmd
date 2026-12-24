@echo off
setlocal
if not defined VST3_SDK exit /b 2
if not exist "%VST3_SDK%\pluginterfaces\vst\ivstcomponent.h" (
  echo Set VST3_SDK to the directory containing Steinberg pluginterfaces.
  exit /b 1
)
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /WX /utf-8 /external:I"%VST3_SDK%" /external:W0 /Fo:"%~dp0host.obj" /Fe:"%~dp0host.exe" "%~dp0host.cpp" /link /Brepro user32.lib ole32.lib
exit /b %errorlevel%
