# Ritualist

CULT OF 23 · Esoteric Instruments

Build one to four bars of drums with eight sample pads. Trim, pitch and reverse individual hits, tap a rhythm live or drop a loop on **Lift rhythm** to copy its timing to the selected pad. **Cut** keeps rests clear. **Spill** lets tails overlap and wrap around the loop.

**[Download the Windows x64 standalone preview](https://github.com/Hoff25/Esoteric-Instruments/raw/refs/heads/main/Latest/Stand%20Alone/Ritualist-0.1.0-Standalone.zip)** · [SHA-256 checksums](SHA256SUMS.txt)

## First use

Extract the ZIP and open Ritualist.exe at low volume. This standalone preview is unsigned. Bring your own samples.

1. Drop a mono or stereo WAV of up to eight seconds onto a row, or click + beside a pad. Drop up to eight files starting at the first row.
2. Click steps to add hits. Shift-click for an accent. Drag to paint and right-drag to erase.
3. Press Space to play or stop. Use 1 to 8 to audition pads. Press F1 for the guide.
4. Save a .ritualist pattern and keep its WAVs in place. You can also open .stamp patterns. For older bank references put the original files in a Samples folder beside Ritualist.exe.
5. Export WAV writes a 48 kHz stereo loop. Slicer is optional and not included.

Ritualist was previously called Stamp. If you also use Slicer, open it separately, choose Drums, and set A to 1/16 at the same BPM. Drag the orange loop handle onto A. The other handle sends one trimmed hit to B.

## Build from source

Use Windows x64, MSVC, CMake 3.25 or newer and the extracted [JUCE 9.0.6 archive](../JUCE-9.0.6.zip). The shared Slicer code needed for the build is included. For the handoff test, point TEST_BANK at a directory with at least two short, audible one-shot WAVs. The folder should contain only supported WAVs. No recordings are distributed.

~~~powershell
cmake -S . -B b -A x64 -DJUCE_DIR=C:/dev/JUCE -DTEST_BANK=C:/dev/test-wavs
cmake --build b --config Release
ctest --test-dir b -C Release --verbose
~~~

## Licence

[AGPL-3.0-only](../../Licenses/AGPL-3.0.md) · [Third-party notices](../../Licenses)
