// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "Engine.h"
#include <juce_core/juce_core.h>
#include <array>
#include <vector>

namespace studio {
struct Asset {
    juce::String name;
    std::vector<float> pcm;
    int rate=0;
    emx::SampleView view() const { return {pcm.data(),int(pcm.size()),rate}; }
};
using Bank=std::array<std::shared_ptr<const Asset>,emx::userCount>;
std::shared_ptr<const Asset> loadWave(const juce::File&,juce::String& error);
bool readSession(const juce::File&,emx::Session&,Bank&);
bool writeSession(const juce::File&,const emx::Session&,const Bank&,bool simulateFailure=false);
// Metadata snapshots can retain unresolved IDs. Disk saves require every used asset.
juce::MemoryBlock encode(const emx::Session&);
bool decode(const juce::MemoryBlock&, emx::Session&);
bool readSession(const juce::File&, emx::Session&);
bool writeSession(const juce::File&, const emx::Session&, bool simulateFailure = false);
}
