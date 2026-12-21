# Local reproduction

Run these commands from the directory containing check.ps1. For the offline browser player alone, create the build directory with `New-Item -ItemType Directory -Force build`, then run `python tools/prepare.py` with Python 3 and open `build/Mutant.html`.

For the full Windows suite, set the paths in check.ps1 and tests/web.cjs to match your tools before running the commands below. Existing data/voices.pcm and data/index.json are sufficient for offline reproduction. Source import is optional. The checkout needs no CMake or JUCE edits.

~~~powershell
New-Item -ItemType Directory -Force -Path build,docs/logs,playtests/2026-12-21
powershell -NoProfile -ExecutionPolicy Bypass -File check.ps1 rerun 'call tools\all.cmd'
~~~

The wrapper selects this workstation's installed Visual Studio 18 Community, Windows SDK, bundled Python and Node, Playwright, Edge and Arduino avr-g++ paths. Adjust local paths in check.ps1 and tests/web.cjs on other machines. The execution policy argument is process-local. For Windows and HTML only, change the command argument to 'call tools\build.cmd'. Rebuilding replaces the two dated playtest copies. Close them first and keep a copy of the reviewed package.

The program bank can be regenerated with tools/import.ps1 and tools/bank.py. The importer retrieves the two upstream revisions in CREDITS.md into build. Preserve the existing bank for comparison. Check the resulting bank against SHA-256 42120b91e6f89279fe11e59d1dbb8f5f6f1e36d46620080225ce00a870384698.

## Implementation · C

- core/voice.h and core/engine.h are C++17 without JUCE or host APIs. tools/prepare.py emits the same bounded numeric functions and panel layout as JavaScript. Keep the shared subset simple. tests/parity.cjs compares quantized audio against native output.
- platform/audio.h handles WinMM. Separate capture and output device threads feed a bounded render kernel. Audio input, MIDI and control messages carry a generation so stale events are ignored after disarm. The browser uses a data-URL AudioWorklet. An isolated, muted telemetry channel carries the playback position. Do not mix this channel into audio.
- tests/standalone.py invokes the dated Windows copy with --probe. It measures nonzero engine blocks while feeding silence to the actual default Windows device. tests/web.cjs uses an isolated muted headless Edge process and simulated capture and MIDI. No microphone or external MIDI hardware is needed.
- platform/tiny.cpp is a compile study only. tools/avr.cmd selects ATtiny85 at 8 MHz. The voice uses flash reads and no table copies in SRAM. The 5,012-byte reduced bank contains the first 1,024 samples of bells 1 and 3, six MSG II tables and six WT AM tables. The compile target fixes speed, window and tone. A single bank control selects the sound. Bank changes silence the current voice until the next edge.
- PB1 is reserved for PWM, PB3 for a conditioned external trigger, PB4 for analog selection and PB0/PB2 for a write-only SSD1306 status display. This study shows group and number with a selection bar. It has no framebuffer or display acknowledgement check. The timer settings imply about 16,393 samples/s with a nominal 8 MHz clock. The desktop source rate is 16,384. No fuses, board or programmer were touched.

**U** · Bench validation would need worst-case interrupt cycles, actual oscillator rate, ADC stability, stack margin, OLED communication, input protection, output filtering and electrical review. No PCB or wiring prescription is supplied. The remaining flash is not evidence that the full desktop controls will fit.
