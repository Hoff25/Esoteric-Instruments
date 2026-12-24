@echo off
setlocal
if not exist build mkdir build
for %%u in (interface processor) do (
    if defined WASI_SDK_PATH (
        "%WASI_SDK_PATH%\bin\clang++.exe" -std=c++17 -fno-exceptions -fno-rtti -O3 -DNDEBUG -mexec-model=reactor -Wl,--strip-all web\%%u.cpp -o build\%%u.wasm || exit /b 1
    ) else (
        zig clang --target=wasm32-wasi --sysroot=../Tools/wasi-sysroot-24.0 -isystem ../Tools/wasi-sysroot-24.0/include/wasm32-wasi/c++/v1 -isystem ../Tools/ziglang/lib/include -std=c++17 -fno-exceptions -fno-rtti -O3 -DNDEBUG -c web/%%u.cpp -o build/mt.o && zig cc -target wasm32-wasi -O3 -mexec-model=reactor -Wl,--strip-all build/mt.o ../Tools/wasi-sysroot-24.0/lib/wasm32-wasi/libc++.a ../Tools/wasi-sysroot-24.0/lib/wasm32-wasi/libc++abi.a -o build/%%u.wasm || exit /b 1
    )
)
python tools\browser.py
