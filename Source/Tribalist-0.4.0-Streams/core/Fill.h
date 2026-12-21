// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "Engine.h"

namespace emx {

enum class FillMode { Repeat, Random, Continue, Answer };

struct FillRequest {
    FillMode mode = FillMode::Repeat;
    int part = Bass, source = Bass;
    int first = 0, last = 7, from = 8, to = 15; // inclusive local step indices
    int count = 3, spacing = 2, low = 36, high = 64;
    int landing = 0, seed = 1, variation = 0;
    bool replace = false, gen = false;
};

struct FillResult {
    Row row{};
    bool ok = false;
    const char* message = "";
};

// Offline only. An optional example supplies the same selected source steps.
FillResult fill(const Pattern&, const FillRequest&, const Row* example = nullptr);

} // namespace emx
