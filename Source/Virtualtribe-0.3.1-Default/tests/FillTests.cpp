// SPDX-License-Identifier: AGPL-3.0-only
#include "Fill.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>

namespace {
using namespace emx;

int failures = 0;
#define CHECK(test) do { if (!(test)) { ++failures; std::printf("FAIL line %d: %s\n", __LINE__, #test); } } while (false)

bool sameCell(const Row& a, const Row& b, int i) {
    return a.hit[i] == b.hit[i] && a.note[i] == b.note[i] && a.gate[i] == b.gate[i];
}

bool sameCells(const Row& a, const Row& b) {
    for (int i = 0; i < 64; ++i)
        if (!sameCell(a, b, i)) return false;
    return true;
}

bool sameRow(const Row& a, const Row& b) {
    return a.seed == b.seed && a.method == b.method && sameCells(a, b);
}

void bass(Pattern& pattern, int step, int note, int gate = 4) {
    pattern.steps[Bass][step] = 1;
    pattern.note[step] = note;
    pattern.gate[step] = gate;
}

int hits(const Row& row, int from, int to) {
    return int(std::count(row.hit + from, row.hit + to + 1, 1));
}

void repeatCopiesAndProtects() {
    Pattern pattern;
    pattern.length[Bass] = 64;
    bass(pattern, 0, 40, 20);
    pattern.note[1] = 41;
    pattern.gate[1] = 13;
    bass(pattern, 2, 44, 9);
    bass(pattern, 8, 52, 16);
    bass(pattern, 9, 53, 12);
    bass(pattern, 63, 54, 4);
    pattern.pin[Bass][8] = pattern.pin[Bass][10] = 1;
    const Row before = pattern.row(Bass);
    FillRequest request;
    request.last = 2;
    request.to = 15;
    request.seed = 123;
    const auto kept = fill(pattern, request);
    CHECK(kept.ok && kept.row.seed == 0 && kept.row.method == 1);
    for (int i : {8, 9, 10, 63}) CHECK(sameCell(kept.row, before, i));
    for (int i : {11, 12, 13, 14, 15}) {
        const int j = (i - 8) % 3;
        CHECK(kept.row.hit[i] == before.hit[j] && kept.row.note[i] == before.note[j] &&
              kept.row.gate[i] == before.gate[j]);
    }
    CHECK(kept.row.hit[10] == 0 && kept.row.hit[13] == 1);

    request.replace = true;
    const auto replaced = fill(pattern, request);
    CHECK(replaced.ok && replaced.row.hit[9] == 0 && replaced.row.note[9] == 41 && replaced.row.gate[9] == 13);
    CHECK(sameCell(replaced.row, before, 8) && sameCell(replaced.row, before, 10));

    // Both destination writes read from the original selection, even with overlap.
    request.from = 1;
    request.to = 2;
    const auto overlap = fill(pattern, request);
    CHECK(overlap.ok && overlap.row.hit[1] == 1 && overlap.row.note[1] == 40);
    CHECK(overlap.row.hit[2] == 0 && overlap.row.note[2] == 41);
}

void randomFitsOrLeavesOriginal() {
    Pattern pattern;
    pattern.length[Bass] = 64;
    bass(pattern, 55, 60);
    bass(pattern, 59, 61);
    pattern.pin[Bass][57] = pattern.pin[Bass][59] = 1;
    const Row before = pattern.row(Bass);
    FillRequest request;
    request.mode = FillMode::Random;
    request.gen = true;
    request.from = 56;
    request.to = 63;
    request.replace = true;
    request.count = 2;
    request.spacing = 2;
    request.low = 49;
    request.high = 49;
    request.seed = std::numeric_limits<int>::max();
    const auto first = fill(pattern, request);
    CHECK(first.ok && first.row.method == 2 && first.row.seed == request.seed);
    CHECK(sameRow(first.row, fill(pattern, request).row));
    CHECK(hits(first.row, 56, 63) == 3);
    for (int i : {55, 56, 57, 58, 59, 60}) CHECK(sameCell(first.row, before, i));
    CHECK(first.row.hit[61] && first.row.hit[63]);
    CHECK(first.row.note[61] == 49 && first.row.note[63] == 49);

    request.count = 3;
    const auto impossible = fill(pattern, request);
    CHECK(!impossible.ok && sameRow(impossible.row, before));
    request.count = 0;
    const auto zero = fill(pattern, request);
    CHECK(zero.ok && sameRow(zero.row, before));

    request.from = 8;
    request.to = 15;
    request.low = 36;
    request.high = 64;
    request.count = 3;
    request.seed = 123;
    const auto draw = fill(pattern, request);
    request.seed = 124;
    const auto nextDraw = fill(pattern, request);
    CHECK(draw.ok && nextDraw.ok && !sameCells(draw.row, nextDraw.row));
}

void continueLearnsAndRanks() {
    Pattern pattern;
    FillRequest request;
    request.mode = FillMode::Continue;
    request.gen = true;
    request.spacing = 1;
    request.low = 24;
    request.high = 72;
    CHECK(!fill(pattern, request).ok);
    bass(pattern, 0, 44);
    auto sparse = fill(pattern, request);
    CHECK(sparse.ok && sparse.row.method == 5 && sparse.row.hit[8]);
    CHECK(std::strstr(sparse.message, "fallback") != nullptr);

    Pattern taught;
    bass(taught, 0, 44, 8);
    bass(taught, 2, 47, 12);
    bass(taught, 5, 50, 16);
    const Row example = taught.row(Bass);
    const auto learned = fill(pattern, request, &example);
    CHECK(learned.ok && learned.row.method == 3 && hits(learned.row, 8, 15) > 0);

    bass(pattern, 2, 47, 12);
    bass(pattern, 5, 50, 16);
    bass(pattern, 7, 47, 8);
    bass(pattern, 9, 57, 24);
    pattern.pin[Bass][9] = pattern.pin[Bass][12] = 1;
    request.landing = 45;
    request.replace = true;
    const auto best = fill(pattern, request);
    CHECK(best.ok && best.row.method == 3 && best.row.seed == request.seed);
    CHECK(sameRow(best.row, fill(pattern, request).row));
    request.variation = 1;
    const auto second = fill(pattern, request);
    request.variation = 2;
    const auto third = fill(pattern, request);
    CHECK(second.ok && third.ok && !sameCells(best.row, second.row) &&
          !sameCells(best.row, third.row) && !sameCells(second.row, third.row));
    for (const auto& result : {best, second, third}) {
        CHECK(sameCell(result.row, pattern.row(Bass), 9) && !result.row.hit[12]);
        for (int i = 0; i < 8; ++i) CHECK(sameCell(result.row, pattern.row(Bass), i));
        int previous = -1;
        for (int i = 8; i < 16; ++i) {
            if (!result.row.hit[i] || i == 9) continue;
            if (previous >= 0) {
                CHECK(i - previous == 2 || i - previous == 3);
                CHECK(std::abs(result.row.note[i] - result.row.note[previous]) == 3);
            }
            previous = i;
        }
    }

    Pattern rising;
    for (int i = 0; i < 4; ++i) bass(rising, 2 * i, 40 + 4 * i);
    request.to = request.from;
    request.variation = 0;
    request.landing = 40;
    const auto low = fill(rising, request);
    request.landing = 56;
    const auto high = fill(rising, request);
    CHECK(low.ok && low.row.hit[8] && low.row.note[8] == 40);
    CHECK(high.ok && high.row.hit[8] && high.row.note[8] == 56);
}

void answerLeavesTheCallAndAuthoredNotesAlone() {
    Pattern pattern;
    for (int i : {0, 2, 5, 8, 11, 14}) bass(pattern, i, 45 + i);
    pattern.steps[Answer][7] = pattern.steps[Answer][9] = 1;
    pattern.note2[9] = 66;
    pattern.gate2[9] = 19;
    pattern.pin[Answer][10] = 1;
    pattern.seed[Answer] = 42;
    pattern.method[Answer] = 4;
    const Row before = pattern.row(Answer);
    FillRequest request;
    request.mode = FillMode::Answer;
    request.part = Answer;
    request.last = 15;
    request.from = 8;
    request.low = 58;
    request.high = 62;
    request.gen = true;
    const auto result = fill(pattern, request);
    CHECK(result.ok && result.row.method == 4 && result.row.seed == request.seed);
    CHECK(sameRow(result.row, fill(pattern, request).row));
    CHECK(hits(result.row, 8, 15) == 3);
    for (int i : {7, 8, 9, 10, 11, 14, 16, 63}) CHECK(sameCell(result.row, before, i));
    for (int i = 8; i < 16; ++i) {
        if (!result.row.hit[i] || before.hit[i]) continue;
        CHECK(!pattern.steps[Bass][i]);
        CHECK(result.row.note[i] >= 58 && result.row.note[i] <= 62);
        CHECK(!result.row.hit[i - 1]);
        if (i < 15) CHECK(!result.row.hit[i + 1]);
    }
    const auto silence = fill(Pattern{}, request);
    CHECK(silence.ok && !hits(silence.row, 0, 63));
    for (int i = 0; i < 16; ++i) bass(pattern, i, 45);
    const auto noGap = fill(pattern, request);
    CHECK(noGap.ok && sameRow(noGap.row, before));
}

void rejectsInvalidRequests() {
    Pattern pattern;
    bass(pattern, 8, 45);
    const Row before = pattern.row(Bass);
    FillRequest request;
    request.mode = FillMode::Random;
    CHECK(!fill(pattern, request).ok && sameRow(fill(pattern, request).row, before));
    request.gen = true;
    request.to = 16;
    CHECK(!fill(pattern, request).ok);
    request.to = 15;
    request.source = Accent;
    CHECK(!fill(pattern, request).ok);
    request.source = Bass;
    request.spacing = 0;
    CHECK(!fill(pattern, request).ok);
    request.spacing = 2;
    request.seed = -1;
    CHECK(!fill(pattern, request).ok);
    request.seed = 0;
    request.low = 23;
    CHECK(!fill(pattern, request).ok);
    request.low = 36;
    request.high = 73;
    CHECK(!fill(pattern, request).ok);
    request.high = 72;
    request.variation = 3;
    CHECK(!fill(pattern, request).ok);
}

} // namespace

int main() {
    repeatCopiesAndProtects();
    randomFitsOrLeavesOriginal();
    continueLearnsAndRanks();
    answerLeavesTheCallAndAuthoredNotesAlone();
    rejectsInvalidRequests();
    if (!failures) std::puts("Fill tests passed");
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
