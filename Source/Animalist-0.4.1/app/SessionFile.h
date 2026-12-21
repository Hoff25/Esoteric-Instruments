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
// If requested, return only the exact current-format bytes decoded or actually published.
bool readSession(const juce::File&,emx::Session&,Bank&,juce::MemoryBlock* opened=nullptr);
bool documentMatches(const juce::File&,const juce::MemoryBlock&);
bool writeSession(const juce::File&,const emx::Session&,const Bank&,bool simulateFailure=false,
                  void (*beforePublish)(const juce::File&)=nullptr,
                  const juce::MemoryBlock* expected=nullptr,juce::MemoryBlock* written=nullptr,
                  juce::String* trouble=nullptr);
// Metadata snapshots can retain unresolved IDs. Disk saves require every used asset.
juce::MemoryBlock encode(const emx::Session&);
bool decode(const juce::MemoryBlock&, emx::Session&);
bool readSession(const juce::File&, emx::Session&);
bool writeSession(const juce::File&, const emx::Session&, bool simulateFailure = false);
}
