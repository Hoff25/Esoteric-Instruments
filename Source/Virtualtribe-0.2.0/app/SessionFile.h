// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "Engine.h"
#include <juce_core/juce_core.h>

namespace studio {
juce::MemoryBlock encode(const emx::Session&);
bool decode(const juce::MemoryBlock&, emx::Session&);
bool readSession(const juce::File&, emx::Session&);
bool writeSession(const juce::File&, const emx::Session&, bool simulateFailure = false);
}
