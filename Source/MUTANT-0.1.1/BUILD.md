# Reproduce MUTANT 0.1.1 · WT AM

Start in the directory containing check.ps1. The sound bank is already included. Create the output directories and run the complete local suite in PowerShell.

~~~powershell
New-Item -ItemType Directory -Force -Path build,docs/logs,playtests/2026-12-21-WT-AM
powershell -NoProfile -ExecutionPolicy Bypass -File check.ps1 wt-suite-rerun 'call tools\all.cmd'
powershell -NoProfile -ExecutionPolicy Bypass -File check.ps1 wt-package-rerun 'python docs\package.py'
~~~

The wrapper uses Visual Studio 18 Community, Windows SDK, Python, Node with Playwright, Edge and Arduino avr-g++. Check paths in check.ps1 and tests/web.cjs on another machine. The dated copies and package are replaced during reproduction. For just the Windows and HTML players, use 'call tools\build.cmd'. To make only the HTML version, create build, then run 'python tools/prepare.py' and open build/Mutant.html.

To reconstruct the 23 upstream waves, run tools/import.ps1 and 'python tools/bank.py --import --export'. For offline use, 'python tools/bank.py --check --export' combines the included 23 tables with fresh calculations for the nine new ones and verifies the bank before exporting. The expected bank SHA-256 is 56365d62034ac730dbb0429101d1056eb83bd2202500f791353ce555affccdc9.

## Implementation · C

- core/voice.h and core/engine.h are C++17 without JUCE or host APIs. tools/prepare.py emits the same bounded numeric functions and panel layout as JavaScript. Keep the shared subset simple. tests/parity.cjs compares quantized audio against native output.
- platform/audio.h handles WinMM. Separate capture and output device threads feed a bounded render kernel. Audio input, MIDI and control messages carry a generation so stale events are ignored after disarm. The browser uses a data-URL AudioWorklet. An isolated, muted telemetry channel carries the playback position. Do not mix this channel into audio.
- tests/standalone.py invokes the dated Windows copy with --probe. It measures nonzero engine blocks while feeding silence to the actual default Windows device. tests/web.cjs uses an isolated muted headless Edge process and simulated capture and MIDI. No microphone or external MIDI hardware is needed.
- The desktop and browser use the same WT AM sample arithmetic. Speed is in thousandths. At each original hundredth, the old Q14 rounding is retained. The other increments carry their fractional remainder across frames. At zero, a short fade leads to silence. The sub uses alternating rounded half cycles. AM Lock derives phase from position and loop count.
- The wet signal uses a 2,048-sample ring with an interpolated 0.55–5.30 ms delay, or four swept all-pass stages. The sub is added after these stages. The sweep is free-running. The two effects crossfade and share the Sweep control. Stop and source changes invalidate delay history and clear filter state.
- tests/listening.cjs uses the archived 0.1.0 output hash in tests/wt-original.sha256. It compares all 23 original tables and their first 2,048 output samples at five speeds and three rates in the dry default patch. The optional --before argument needs the separately retained 0.1.0 HTML file. The old player is expected to fail the new controls.
- platform/tiny.cpp is a reduced compile-only ATtiny85 study with WT AM waves 01–07 and 24–32, fixed playback speed and modulation, PWM, trigger and OLED. It has no sub, modulation effects or AM Lock. No hardware programming or bench test was performed.
