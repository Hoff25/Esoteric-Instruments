# ANARCHIST 0.3.1

Esoteric Instruments / Cult-of-23 — standalone drone synthesizer prototype for Windows x64.

## Run the instrument

Download `Anarchist-0.3.1-Standalone-Windows-x64.zip`, extract it, and run `Anarchist.exe`. Start with low monitoring volume, press **PWR** to start the drone, and press **Esc** to mute. See [PLAY.txt](PLAY.txt) for the controls.

The ZIP includes the standalone executable, play instructions, and the original `Source/` directory. The same source files are available directly in this repository for development.

## Build and test

The included cross-build script targets Windows x64 from a Linux x86-64 build environment with GNU C++ and binutils supporting `i386pep`.

```sh
bash build.sh
```

The optional offline check uses Cairo:

```sh
g++ -std=c++17 -O2 -fno-builtin Check.cpp -o build/check -l:libcairo.so.2
build/check
```

This is an unsigned playtest prototype. Native Windows audio, timing and window behavior still need on-device verification.
