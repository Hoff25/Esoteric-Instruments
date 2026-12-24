# Interform

Two-input spectral morphing for Windows x64, available as a standalone application and a VST3 effect. Both share the same engine, five processing modes and XY pad.

**[Download the 0.1.0 Windows preview](https://github.com/Hoff25/Esoteric-Instruments/raw/refs/heads/main/Downloads/Interform-0.1.0-Windows-x64-preview.zip)** · [SHA-256 checksums](./SHA256SUMS.txt)

## First use

Extract the ZIP before opening the application. No installer is included.

- **Standalone** — Open `Interform.exe`, choose **Load file...** for A and B, then **Play both**. Drag the XY pad and switch algorithms. **Save session** keeps the setup. **Export WAV...** renders the result.
- **VST3** — Keep the entire `Interform.vst3` folder together. Load it as an effect on A and send B to its stereo sidechain. Leave **Dual mono** off for two stereo sources. Use **Routing ?** for help.
- **One stereo input** — Enable **Dual mono** to use left as A and right as B.

## Verification

The local Windows tests passed for the core, adapter, standalone and VST3. The plug-in ran in an isolated host with 4,371 blocks of captured Bitwig transport timing. Offline output after state restoration matched real-time output in that test. Bypass preserves both original channels with Dual mono and Align A enabled.

This preview still needs live testing in Bitwig and Ableton Live, including two-source routing, automation, reopen and bounce. Listening and comparison with the reference remain open.

## Build from source

Use a Windows x64 MSVC toolchain, CMake 3.25 or newer and the [JUCE source archive](../JUCE-9.0.6.zip) extracted to a local folder. The preview used JUCE 9.0.6. Set JUCE_DIR to your checkout.

```powershell
cmake -S . -B b -A x64 -DJUCE_DIR=C:/dev/JUCE
cmake --build b --config Release
ctest --test-dir b -C Release --verbose
```

To run the timing replay from a fresh clone, use PowerShell in the repository root after building.

```powershell
$copy = 'playtests/2026-12-24-Host'
Expand-Archive ../../Downloads/Interform-0.1.0-Windows-x64-preview.zip -DestinationPath $copy
New-Item -ItemType Directory -Force docs/logs | Out-Null
.\run.ps1 replay b/Release/Probe.exe "$copy/Interform.vst3" tests/fixtures/bitwig-137bpm-192.csv
```

The original workspace shortcut `.\Bitwig.ps1 -Action Replay` looks for the same fixture in a sibling project. The explicit command above uses the included copy.

## Optional live Bitwig check

With the archive extracted to the dated playtest folder as above, use `.\Bitwig.ps1 -Action Arm` before loading a fresh instance from that folder in a test project. Run `.\Bitwig.ps1 -Action Read` to see whether A and external B were active together. Use `.\Bitwig.ps1 -Action Stop` to finish early. The check is off by default and expires after ten minutes. It stores counters beside the playtest copy without recording audio, MIDI or project names.

## Licence

Interform follows the collection's [AGPL-3.0-only licence](../../Licenses/AGPL-3.0.md). See the [third-party notices](../../Licenses) for JUCE and the VST3 SDK.
