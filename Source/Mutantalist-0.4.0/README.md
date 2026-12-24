# Mutantalist 0.4.0

A sample slicer and stereo effects instrument by Cult of 23. Play twelve built-in studies or bring a WAV, cut up to 32 regions and move through them with four independent LFOs.

**[Download all three editions](https://github.com/Hoff25/Esoteric-Instruments/raw/refs/heads/main/Downloads/Mutantalist-0.4.0.zip)** · [Offline HTML](https://github.com/Hoff25/Esoteric-Instruments/raw/refs/heads/main/Latest/Browser/Mutantalist-0.4.0.html) · [Windows x64 VST3](https://github.com/Hoff25/Esoteric-Instruments/raw/refs/heads/main/Latest/VST/Mutantalist-0.4.0-VST3.zip) · [Windows x64 standalone](https://github.com/Hoff25/Esoteric-Instruments/raw/refs/heads/main/Latest/Stand%20Alone/Mutantalist-0.4.0-Standalone.zip)

## First cut

1. Download and extract the ZIP. Open the HTML locally in desktop Chrome or Edge, launch the standalone, or load the VST3 as an instrument. Start with low volume.
2. Open **Examples** and select a study. Each tile loads a complete sound. Turn **Sample Select** to change the material while keeping the current effects.
3. In **Slicer**, click **Cut Study** or **Load WAV**. Click **8** for eight even slices or **Auto** for onset detection. Click a slice to hear it.
4. Double-click to split. Drag a marker to move it, scroll to nudge, hold Shift for one frame or right-click to join. Drag the orange ends on the upper waveform to trim.
5. **Save Cut** writes the trimmed source at 48 kHz in stereo, before effects. **Examples → My Sample** brings back the last working copy. A new import or Cut Study replaces it.

**Voice** controls level, bass and ring modulation. **Delay + Grain** shapes stereo echoes and grain playback. **FX A/B** routes two effects in series. **LFO** moves Sample Select, Speed, Head and Tail independently. Open **?** for shortcuts and clock options.

## In a DAW

Keep the entire `Mutantalist.vst3` folder together. Place it in a Windows x64 VST3 directory scanned by the host, rescan, and load it on an instrument track. It has a distinct plug-in ID from MUTANT.

- Any note triggers the selected region. On MIDI channel 10, notes 36 through 67 address regions 1 through 32 when present. Playback is monophonic. Releasing the last held note stops a note-triggered sound.
- **Free → Start** latches playback. **MIDI → Start** follows the host transport and tempo. **Pulse → Start** listens to the first channel of the optional auxiliary input.
- The four Play dials accept host automation. The project saves the working audio, slices, effects and modulation settings. Reopening starts stopped. A long imported clip can increase the project size.

## Compatibility

The Windows builds are unsigned. The browser version is a single local file. External MIDI and audio inputs need browser support and permission. The browser and standalone keep edits in memory until closed. Save cuts you want to keep.

Tested in muted desktop Chrome, the standalone probe, a Steinberg-interface test host and a separate JUCE host. Live and Bitwig sessions and physical inputs have not been verified for this build.

## Build from source

Use a working copy with a writable parent folder. The build scripts put the three players one level above this folder. The supplied `data/material.wav` bank contains the twelve prepared studies. No separate kick WAVs are required.

From this directory in a Visual Studio x64 Developer Command Prompt with C++17, a Windows SDK and Python 3.12 available, run the commands for the desired format.

| Target | Command | Additional dependency |
|---|---|---|
| Standalone | `call tools\windows.cmd` | None |
| VST3 | `call vst\build.cmd` | Set `VST3_SDK` to a VST3 SDK root with Steinberg's MIT-licensed `pluginterfaces` headers, as in the repository's JUCE 9.0.6 archive |
| HTML | `call web\build.cmd` | Set `WASI_SDK_PATH` to a Windows WASI SDK with a Clang C++ compiler, or use the build configuration below |

The published HTML used Zig 0.13.0 on PATH, its unpacked compiler directory at `../Tools/ziglang`, and the WASI SDK 24 sysroot at `../Tools/wasi-sysroot-24.0`. The two WebAssembly modules use the project's C++ panel, engine and slicer. The HTML embeds both modules, the AudioWorklet, the bank and the runtime notices.

### Checks

- `call tests\native.cmd` uses NumPy for test fixtures and runs the muted app and C++ regression checks.
- `call vst-test\build.cmd`, then `vst-test\host.exe "%CD%\..\Mutantalist.vst3\Contents\x86_64-win\Mutantalist.vst3"` checks the loadable bundle in a hidden host. An optional second host is under `tests/compat`. Configure it with CMake and `JUCE_DIR` pointing to JUCE 9.0.6.
- `node tests/browser.cjs` uses Playwright and desktop Chrome with audio muted. Set `CHROME` to override the browser path.
- `cl /nologo /std:c++17 /EHsc /O2 /MT /Fo:build\ /Fe:build\meters.exe tests\meters.cpp` followed by `node tests/meters.cjs` compares the browser and native output meters.

See [credits and noncommercial share-alike terms](CREDITS.md), [Steinberg's notice](Steinberg-LICENSE.txt) and [browser runtime notices](web/NOTICES.txt).
