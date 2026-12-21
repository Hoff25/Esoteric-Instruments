// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "SessionFile.h"
#include <functional>

namespace studio {
enum class ExportKind { Mix, Stems, Kit };

// Worker only. Destination must be a new .wav (mix) or a new directory.
// One active pattern from the downbeat, optionally followed by 2 seconds of decay.
// Kit uses both slots and ignores the transport options. Empty result means success.
juce::String writeExport(const juce::File& destination, ExportKind kind, int bars, bool tail,
                         const emx::Session&, const Bank&);
void runExportChecks(const juce::File& folder,
                     const std::function<void(bool, const juce::String&)>& check);
} // namespace studio
