// SPDX-License-Identifier: MIT
#pragma once
#include <vector>

namespace ei::perc {
// Temporary, distinguishable one-shot test sounds, generated in code at the playback rate.
// No files and no random number generator: the noise is a fixed hash of the sample index, so
// every call returns identical samples. Each sound peaks at exactly testSoundPeak and ends at zero.
// Sound order matches the rows: kick, snare, clap, closed hat, open hat, tom, rim, bell.
// 0.2 leaves room for all eight rows on one step: at hit level their sum stays below the output clamp.
constexpr float testSoundPeak = 0.2f;

// Length in seconds of test sound 'sound' (0 to 7); 0 for any other index.
double testSoundSeconds(int sound) noexcept;

// Allocates: call outside the audio thread. Unusable rates fall back to 48 kHz.
std::vector<float> makeTestSound(int sound, double sampleRateHz);
}
