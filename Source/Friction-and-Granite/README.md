# Friction and Granite

[Download both instruments with listening examples](https://github.com/Hoff25/Esoteric-Instruments/raw/refs/heads/main/Downloads/Friction-and-Granite.zip)

Extract the ZIP and open either HTML file in desktop Chrome or Edge. Each instrument runs offline. Start with the volume low and drag on the green pad.

### Friction r3a

[Player](../../Latest/Browser/Friction-r3a.html) · [Rubber](listen/Rubber.wav) · [Metal through Rubber to Glass](listen/Morph.wav)

Try **1** for Metal, **2** for Rubber and **3** for Glass. Hold a note while turning the wheel to change material. In the middle 30% of the slider, two recorded stretches follow your gesture and a short recoil plays when you let go. The outer positions blend with modeled Metal and Glass. Inside the circles those materials settle into a sustained tone.

### Granite r3

[Player](../../Latest/Browser/Granite-r3.html) · [Pressure sweep](listen/Granite.wav)

Start near the bottom and move upward from air and rotor sounds through stone scraping into low bass. Pause at about 80% pressure to hear the stone over the bass. At the top edge you hear just the filtered middles of the kicks. Change Material as you play to move among different textures.

### Movement

Select **Trace**, then drag for up to 30 seconds. **Loop** repeats the gesture and leaves the material and dials live. **Hold** sustains without a finger on the pad. Press **Escape** to stop. Changing windows stops playback. Reloading clears the recorded gesture.

### Build

From the repository root, enter `Source/Friction-and-Granite/Friction` or `Source/Friction-and-Granite/Granite` and run `python -B tools/build.py` with Python 3.11 or later. Each generator uses the C++ voice, interface files and the audio embedded in the corresponding checked-in player under `Latest/Browser`. The output is in `out/`. Compare it with the checksum in [Latest](../../Latest/SHA256SUMS.txt). The downloadable pair includes this same folder structure.

### Credits

- Friction’s synthesis draws on [Thoret et al., DAFx 2013](https://dafx.de/paper-archive/2013/papers/35.dafx2013_submission_44.pdf). Rubber uses processed excerpts of “Rubber Stetch” by freesound_community, [Pixabay](https://pixabay.com/sound-effects/search/rubber/).
- Granite incorporates processed rock, concrete, city and rotor sounds from Valve’s *Half-Life 2*. The bass textures use short filtered excerpts of five kicks from [Sample Focus](https://samplefocus.com/).
- [Friction recording details](Friction/web/bank.json) and [Granite recording details](Granite/web/bank.json) list the source files and cut points.

The recordings belong to their respective rights holders. The repository’s software licence does not cover third-party audio. No separate permission to redistribute the recordings is granted here.
