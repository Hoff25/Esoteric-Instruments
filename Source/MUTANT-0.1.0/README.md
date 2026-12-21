# MUTANT 0.1.0  /  GMØ + MSG

Noncommercial playtest · 21 December 2026 · [Credits and source history](CREDITS.md)

[Download both players, the demo and source](https://github.com/Hoff25/Esoteric-Instruments/releases/download/devices-2026-12-21-r3/MUTANT-0.1.0.zip) · [150 BPM demo](https://github.com/Hoff25/Esoteric-Instruments/releases/download/devices-2026-12-21-r3/MUTANT-150-BPM.wav)

![MUTANT showing the first GMØ bell, waveform, controls and clock sources](docs/native.png)

**Open either Mutant.exe on Windows x64 or Mutant.html in Edge.** Both include the sounds. Neither needs an installer, server, DAW or network connection for playback. The Windows build uses the default stereo output at 48 kHz. The local browser build starts audio on the first Bang or Start. If an archive is used, extract it first.

## Play it

1. Start with the monitor level low. **Space** or **Bang** plays the first bell. Drag Specimen up to switch sound. You can switch while playing.
2. Turn **Loop** on with **L**, press Space, then bring Tail down to 1%. Move Head slowly through the sample. With Tail at zero the slice is ten samples long. Head selects the start, Tail sets the proportion of remaining material after the minimum window.
3. Choose **MSG II**, press Space and turn Gnarl up. Try Speed at 0.75×, then 1.50×. For metallic modulation choose **WT AM** and sweep AM Rate past its midpoint. The display reads 100 there, then climbs to 3000 at the top.
4. **Esc** or **Stop** immediately silences the voice and disarms the clock. **I** opens help. Press Esc to close help first if it is open.

Each bank change sets Specimen to 01, recalls its default tone and selects one-shot for bells or loop for waves. Head, Tail, Speed and Level stay put. Double-click a knob to return to its starting value. Drag vertically, scroll, or hold Shift while dragging for small changes. Settings start fresh on launch.

The display shows the source waveform, selected region, length in sample cells, playhead and clock state. Its waveform is drawn before modulation and gain. At oscillator speeds the display samples only a fraction of the playback cycles.

## Clock

Select a source, set the rate and press Start or Arm. Changing source stops playback. A manual Bang remains available. The indicator flashes for each accepted trigger.

| Source | Behavior |
| --- | --- |
| Manual | Bang only. Loop repeats the slice until stopped or switched off. |
| INT | 30–300 BPM. Tap the sides of each value field or drag vertically. Select quarter, eighth, sixteenth or thirty-second notes. |
| MIDI | 24 clocks per quarter. The rate sets 24, 12, 6 or 3 clocks between hits. The first clock after arming or Start triggers. Stop, Reset or song position change releases the voice. Start or Continue enables clocking again. |
| Pulse | Positive edges on input channel 1. Default threshold is 20% full scale with a lower rearm level and 10 ms guard. Divide by 1, 2, 4 or 8. The first edge triggers. No live input monitoring. |

**Use a line-level pulse through an appropriate audio interface.** Check input ratings and attenuation before connecting any modular source. This project provides no physical voltage protection. Only arm Pulse when you intend to use an audio input. A browser may request microphone permission.

- Windows offers a device menu on Arm when multiple inputs exist. Pulse needs stereo 48 kHz capture. Stop and arm again to choose a different device.
- The browser starts with the default audio device or first MIDI input. After granting access, open **I** to select another input, close help and rearm. Browser permissions and support vary. Use the EXE if Web MIDI is unavailable locally.
- If an established clock disappears, the voice stops after one second for MIDI or four for Pulse. Sync resumes with the next eligible clock. Very slow pulse streams can exceed the timeout. External timing depends on the device and host buffers.

## Audio tour

The 16-second demo is a programmed monophonic render at 150 BPM. Compare the opening eight bell hits, shortened bell slices at 3.2 s, MSG II at 6.4 s, wavetable AM at 9.6 s and tiny looping bell slices at 12.8 s. The performance script is in tests/demo.cpp. The player itself makes no automatic musical selections.

## Scope

**C** · Adapted from Ross Fish's GMØ and MSG. The desktop and browser have 8 bells, 16 MSG II wavetables and 23 expansion waves. This adaptation omits the physical bipolar CV jacks, separate loop gate, other MSG synth modes and analog output circuitry. The software adds an internal clock, two external sources, a display, independent tone control, DC blocking and bounded output. Read [CREDITS.md](CREDITS.md) for source pins, adjustments and CC BY-NC-SA notices.

**U** · Physical clock connections and the ATtiny85 prototype have yet to be tested on hardware. The Windows application is unsigned.
