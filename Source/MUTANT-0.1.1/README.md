# MUTANT 0.1.1 · WT AM

**[Download MUTANT 0.1.1](https://github.com/Hoff25/Esoteric-Instruments/releases/download/devices-2026-12-21-r4/MUTANT-0.1.1.zip)** · [Offline HTML player](https://github.com/Hoff25/Esoteric-Instruments/releases/download/devices-2026-12-21-r4/MUTANT-0.1.1.html) · [150 BPM comparison](https://github.com/Hoff25/Esoteric-Instruments/releases/download/devices-2026-12-21-r4/MUTANT-150-BPM.wav) · [Nine new waves](https://github.com/Hoff25/Esoteric-Instruments/releases/download/devices-2026-12-21-r4/MUTANT-Nine-Waves.wav)

MUTANT is a WT AM instrument with 32 wavetables. Slow the loop to a crawl, add an octave below it and sweep a flanger or phaser across the upper voice. The sub stays dry.

![MUTANT with the Hollow wave, octave sub and flanger selected](docs/panel-live.png)

Open **Mutant.exe** on Windows x64 or **Mutant.html** in Edge. Extract the ZIP first. Both players work offline. The Windows application is unsigned. Start at low volume.

**Try this first.** Press **2** for Rubber, **R** for 1:1 AM, **B** for the lower octave, then **Space**. Press **P** to bring in the phaser. Move Speed down slowly. Tap **F** to switch to the flanger. Tap **F** again to turn it off. **Esc** stops the sound and clears the effects.

## Listen

In **Mutant - 150 BPM.wav**, the same four bars repeat at matched RMS levels. Listen for changes to the bass on the first two passes and movement above it on the next two.

| Start | Layers |
|---|---|
| 0.0 s | WT AM alone |
| 6.4 s | WT AM and sub |
| 12.8 s | WT AM and sub with flanger |
| 19.2 s | WT AM and sub with phaser |

The first two bars of each pass use Rubber at 1:1, the next two use Reed at 2:1. The render uses Sub Level 63%, FX Mix 62% and a 3.2 s sweep. The notes and gates were programmed in the demo. No sequencer runs in the player.

## Play

- **Space / Bang** retriggers. **L** toggles looping, initially on. Press **I** for help.
- **Specimen** selects one of 32 WT AM waves. The original 23 retain their numbering. Keys **1–9** select waves 24–32 without changing the controls.
- **Speed** runs from 0.000× to 1.500×. The first 40% of travel reaches 0.200×. The orange dot at 80% marks 1.000×. Shift + wheel trims by 0.001×. Double-click to return to 1×. Zero fades to silence and holds the playhead. Bang or clock triggers can still reset it.
- **Head** sets the start. **Tail** sets how much of the remaining wave plays, down to ten samples. Try shortening Tail if you slow down so far that the sub drops out of earshot.
- **B / Sub -1** adds one bass cycle every two passes through the selected slice. The sub follows the loop and bypasses both effects. Sub Level sets its strength.
- **F / Flange** mixes in a moving short delay with feedback. **P / Phaser** sweeps two notches through the sound. Select one at a time. Press the lit button to bypass it. Drag the sliders horizontally. FX Mix controls the effect amount. Sweep is the duration of a complete cycle in seconds. At 150 BPM, 3.2 s spans two bars. The sweep runs freely.
- **R / AM Lock** changes AM Rate into AM Ratio. Start at 1:1 for one modulation cycle per loop. Try 3:2 for a pattern that repeats every two loops or 2:1 for a brighter edge. Turn Lock off to recover the previous free AM Rate. Lock follows the slice length and Speed.
- The display shows the source wave, selected region and playback position. Drag the knobs vertically, scroll or hold Shift for fine adjustment. Double-click resets a control.

## The nine new cycles

**Nine original waves.wav** plays one bar per wave at 150 BPM. The first half of each bar uses 1:1 AM and the second half uses free AM. The **Original waves** folder contains the unprocessed WAVs. Loop each file in a sampler to hear it as a sustained tone.

| Key | Wave | Construction |
|---|---|---|
| 1 | 24 Hollow | Fundamental, third and fifth harmonics |
| 2 | 25 Rubber | A sine with a bent phase curve |
| 3 | 26 Reed | Soft saturation with a fifth harmonic |
| 4 | 27 Tine | Fourth, ninth and seventeenth harmonics |
| 5 | 28 Vowel | Modulated third and eighth harmonics |
| 6 | 29 Razor | Fifteen harmonics falling in amplitude |
| 7 | 30 Bottle | An offset wave with a prominent second harmonic |
| 8 | 31 Wire | Two interacting phase cycles and an eleventh harmonic |
| 9 | 32 Coil | A folded sine and a moving seventh harmonic |

Each wave has 238 samples. The formulas and phase offsets are in tools/bank.py in the source. These waves were synthesized for MUTANT without external recordings.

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

## Credits and scope

This listening prototype uses the MSG Wavetable Amplitude Modulation engine. See [credits and CC BY-NC-SA notices](CREDITS.md). Physical clock inputs, the ATtiny85 implementation and live latency remain unverified. Keep the credits with the files.
