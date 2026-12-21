// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>

namespace ei::perc {
// What the drum machine does with one MIDI message, read from its raw bytes in place. Reading the
// bytes directly (rather than through an owning message object) never allocates, so long messages
// such as System Exclusive pass through the audio thread untouched.
struct MidiAction {
    enum Kind : std::uint8_t { none, noteOn, allSoundOff, allNotesOff };
    Kind kind = none;
    int note = 0;
    int velocity = 0;
};

// Note-on with velocity above 0 triggers; note-on with velocity 0 is a note-off, which one-shots
// ignore. Controller 120 (all sound off) and 123 (all notes off) on any channel. Everything else,
// including System Exclusive and two-byte messages, is ignored.
inline MidiAction readMidi(const std::uint8_t* data, int size) noexcept {
    if (data == nullptr || size < 3) return {};
    const int status = data[0] & 0xf0;
    const int first = data[1] & 0x7f;
    const int second = data[2] & 0x7f;
    if (status == 0x90 && second > 0) return {MidiAction::noteOn, first, second};
    if (status == 0xb0 && first == 120) return {MidiAction::allSoundOff, 0, 0};
    if (status == 0xb0 && first == 123) return {MidiAction::allNotesOff, 0, 0};
    return {};
}
}
