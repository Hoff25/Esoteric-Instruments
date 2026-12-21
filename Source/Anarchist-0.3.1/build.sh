#!/bin/bash
set -eu
cd "$(dirname "$0")"
mkdir -p build
g++ -std=c++17 -mabi=ms -mno-red-zone -fno-ident -fno-asynchronous-unwind-tables -fno-exceptions -fno-rtti -O2 -fno-builtin -fno-stack-protector -fno-strict-aliasing -c Main.cpp -o build/plugin.o
cd build
imports(){
 name=$1;shift
 printf '%s\n' "LIBRARY $name.dll" EXPORTS "$@" > "$name.def"
 ld -mi386pep --dll "$name.def" --out-implib "$name.a" -o "$name.stub" 2> "$name.log" || { test -f "$name.a" && ! grep -v 'cannot export .*symbol not defined' "$name.log"; }
}
imports KERNEL32 GetModuleHandleW ExitProcess
imports winmm waveOutOpen waveOutPrepareHeader waveOutWrite waveOutReset waveOutUnprepareHeader waveOutClose
imports msvcrt cos exp log memset pow sin tan tanh
imports USER32 RegisterClassW GetMessageW DispatchMessageW PostQuitMessage ShowWindow AdjustWindowRect LoadCursorW MessageBoxW SetTimer KillTimer CreatePopupMenu AppendMenuA TrackPopupMenu DestroyMenu GetCursorPos BeginPaint CallWindowProcW CreateWindowExW DefWindowProcW DestroyWindow DrawTextA EndPaint FillRect GetWindowLongPtrW InvalidateRect ReleaseCapture SetCapture SetWindowLongPtrW
imports GDI32 BitBlt CreateCompatibleBitmap CreateCompatibleDC CreateFontA CreatePen CreateSolidBrush DeleteDC DeleteObject Ellipse LineTo MoveToEx SelectObject SetBkMode SetTextColor
ld -mi386pep --subsystem windows -e start --dynamicbase --nxcompat --no-insert-timestamp -s plugin.o *.a -o ../Anarchist.exe
