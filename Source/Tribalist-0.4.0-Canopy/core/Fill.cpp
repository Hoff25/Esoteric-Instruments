// SPDX-License-Identifier: AGPL-3.0-only
#include "Fill.h"
#include <algorithm>
#include <array>
#include <cstdlib>
#include <random>
#include <vector>

namespace emx {
namespace {

constexpr int steps = 64;
constexpr int repeatV1 = 1, randomV1 = 2, continueV1 = 3, answerV1 = 4;
constexpr int continueRepeatV1 = 5;

bool in(int value, int first, int last) {
    return value >= first && value <= last;
}

bool pitched(int part) {
    return part == Bass || part == Answer;
}

bool validSource(const Row& row, const FillRequest& request) {
    for (int i = request.first; i <= request.last; ++i) {
        if (row.hit[i] > 1) return false;
        if (pitched(request.source) &&
            (!in(row.note[i], 24, 72) || !in(row.gate[i], 1, 64))) return false;
    }
    return true;
}

bool editable(const Pattern& pattern, const FillRequest& request, const Row& row, int i) {
    return !pattern.pin[request.part][i] && (request.replace || !row.hit[i]);
}

FillResult stamp(Row row, int seed, int method, const char* message) {
    row.seed = seed;
    row.method = method;
    return {row, true, message};
}

Row repeat(const Pattern& pattern, const FillRequest& request, const Row& source, Row row) {
    const int size = request.last - request.first + 1;
    for (int i = request.from; i <= request.to; ++i) {
        if (!editable(pattern, request, row, i)) continue;
        const int j = request.first + (i - request.from) % size;
        row.hit[i] = source.hit[j];
        if (pitched(request.part) && pitched(request.source)) {
            row.note[i] = source.note[j];
            row.gate[i] = source.gate[j];
        }
    }
    return row;
}

Row clearDestination(const Pattern& pattern, const FillRequest& request, Row row) {
    if (request.replace) {
        for (int i = request.from; i <= request.to; ++i)
            if (!pattern.pin[request.part][i]) row.hit[i] = 0;
    }
    return row;
}

bool spaced(const Row& row, int length, int step, int spacing) {
    const int first = std::max(0, step - spacing + 1);
    const int last = std::min(length - 1, step + spacing - 1);
    for (int i = first; i <= last; ++i)
        if (row.hit[i]) return false;
    return true;
}

void addHit(Row& row, int part, int step, int note, int gate) {
    row.hit[step] = 1;
    if (pitched(part)) {
        row.note[step] = std::uint8_t(note);
        row.gate[step] = std::uint8_t(gate);
    }
}

// Draw with a fixed mapping so the same seed works across C++17 libraries.
int draw(std::mt19937& random, int count) {
    return int((std::uint64_t(random()) * std::uint64_t(count)) >> 32);
}

FillResult randomFill(const Pattern& pattern, const FillRequest& request, const Row& original) {
    if (!request.count) return {original, true, "No hits requested"};
    Row row = clearDestination(pattern, request, original);
    std::array<bool, steps> available{};
    std::array<int, steps + 1> capacity{};
    for (int i = request.to; i >= request.from; --i) {
        available[i] = !pattern.pin[request.part][i] &&
                       spaced(row, pattern.length[request.part], i, request.spacing);
        capacity[i] = capacity[i + 1];
        if (available[i])
            capacity[i] = std::max(capacity[i], 1 + capacity[std::min(steps, i + request.spacing)]);
    }
    if (capacity[request.from] < request.count)
        return {original, false, "Hit count and spacing do not fit"};

    std::mt19937 random{std::uint32_t(request.seed)};
    int start = request.from;
    for (int remaining = request.count; remaining; --remaining) {
        std::array<int, steps> choices{};
        int size = 0;
        for (int i = start; i <= request.to; ++i)
            if (available[i] && capacity[std::min(steps, i + request.spacing)] >= remaining - 1)
                choices[size++] = i;
        const int i = choices[draw(random, size)];
        const int note = request.low + draw(random, request.high - request.low + 1);
        addHit(row, request.part, i, note, row.gate[i]);
        start = i + request.spacing;
    }
    return stamp(row, request.seed, randomV1, "Random");
}

struct Phrase {
    std::array<int, steps> at{};
    int count = 0;
};

Phrase phrase(const Row& row, const FillRequest& request) {
    Phrase result;
    for (int i = request.first; i <= request.last; ++i)
        if (row.hit[i]) result.at[result.count++] = i;
    return result;
}

struct Interval {
    int gap = 0, offset = 0;
};

bool operator==(Interval a, Interval b) {
    return a.gap == b.gap && a.offset == b.offset;
}

struct Context {
    Interval previous{}, last{};
    void add(Interval interval) {
        previous = last;
        last = interval;
    }
};

struct Transition {
    Context before;
    Interval next;
    int gate, accent;
};

Context learn(const Pattern& pattern, const FillRequest& request, const Row& row,
              const Phrase& source, std::vector<Transition>& transitions) {
    Context context;
    for (int i = 1; i < source.count; ++i) {
        const int current = source.at[i], previous = source.at[i - 1];
        const bool synth = pitched(request.source);
        const Interval interval{current - previous, synth ? row.note[current] - row.note[previous] : 0};
        transitions.push_back({context, interval, synth ? row.gate[current] : 4,
                               pattern.steps[Accent][current % 16]});
        context.add(interval);
    }
    return context;
}

int contextMatch(const Context& wanted, const Context& observed) {
    if (!wanted.last.gap || !(wanted.last == observed.last)) return 0;
    return wanted.previous.gap && wanted.previous == observed.previous ? 2 : 1;
}

struct Ending {
    Row row;
    int score;
};

bool sameCells(const Row& a, const Row& b) {
    return std::equal(a.hit, a.hit + steps, b.hit) &&
           std::equal(a.note, a.note + steps, b.note) &&
           std::equal(a.gate, a.gate + steps, b.gate);
}

FillResult continueFill(const Pattern& pattern, const FillRequest& request, const Row& original,
                        const Row& source, const Row* example) {
    constexpr int tries = 48;
    const Phrase call = phrase(source, request);
    if (!call.count) return {original, false, "Add a source hit to continue"};
    std::vector<Transition> transitions;
    const Context initialContext = learn(pattern, request, source, call, transitions);
    if (example) learn(pattern, request, *example, phrase(*example, request), transitions);
    if (transitions.size() < 2)
        return stamp(repeat(pattern, request, source, original), request.seed, continueRepeatV1,
                     "Repeat fallback: add another source hit for Continue");

    const Row base = clearDestination(pattern, request, original);
    const int length = pattern.length[request.part], span = request.to - request.from + 1;
    const int sourceSpan = request.last - request.first + 1;
    const int expected = std::max(1, (span * call.count + sourceSpan / 2) / sourceSpan);
    const int first = call.at[0], last = call.at[call.count - 1];
    const int preferredStart = request.from + first - request.first;
    int landing = request.landing;
    if (!landing) {
        landing = original.note[0];
        if (!original.hit[0] && pitched(request.source)) landing = source.note[first];
    }
    std::array<bool, steps> available{};
    std::array<int, steps> starts{};
    int startCount = 0;
    for (int i = request.from; i <= request.to; ++i) {
        available[i] = !pattern.pin[request.part][i] && spaced(base, length, i, request.spacing);
        if (available[i]) starts[startCount++] = i;
    }
    if (!startCount) return {original, false, "No space for Continue"};
    std::stable_sort(starts.begin(), starts.begin() + startCount, [=](int a, int b) {
        return std::abs(a - preferredStart) < std::abs(b - preferredStart);
    });

    std::mt19937 random{std::uint32_t(request.seed)};
    std::vector<Ending> endings;
    for (int attempt = 0; attempt < tries; ++attempt) {
        Row candidate = base;
        Context context = initialContext;
        int step = starts[attempt % std::min(4, startCount)];
        const auto& opening = transitions[draw(random, int(transitions.size()))];
        int note = pitched(request.source) ? source.note[first] : original.note[step];
        if (attempt % 3 != 0 && pitched(request.source)) note = source.note[last] + opening.next.offset;
        note = std::clamp(note, request.low, request.high);
        addHit(candidate, request.part, step, note, pitched(request.source) ? source.gate[first] : 4);
        int count = 1, score = -3 * std::abs(step - preferredStart);

        while (step < request.to) {
            std::array<const Transition*, 2 * steps> choices{};
            int choiceCount = 0, bestMatch = -1;
            for (const auto& transition : transitions) {
                const int next = step + transition.next.gap;
                if (next > request.to || transition.next.gap < request.spacing || !available[next])
                    continue;
                const int match = contextMatch(context, transition.before);
                if (match < bestMatch) continue;
                if (match > bestMatch) choiceCount = 0;
                bestMatch = match;
                choices[choiceCount++] = &transition;
            }
            if (!choiceCount) break;
            // Some candidates end early to leave room before the landing.
            if (count >= expected && attempt % 3 == 1) break;
            const auto& chosen = *choices[draw(random, choiceCount)];
            step += chosen.next.gap;
            const int desired = note + chosen.next.offset;
            note = std::clamp(desired, request.low, request.high);
            addHit(candidate, request.part, step, note, chosen.gate);
            context.add(chosen.next);
            ++count;
            score += bestMatch + (chosen.accent && pattern.steps[Accent][step % 16] ? 2 : 0);
            if (pitched(request.part)) score -= std::abs(desired - note);
        }
        score -= 8 * std::abs(expected - count);
        if (pitched(request.part)) score -= 2 * std::abs(landing - note);
        const auto duplicate = std::find_if(endings.begin(), endings.end(), [&](const Ending& ending) {
            return sameCells(candidate, ending.row);
        });
        if (duplicate == endings.end()) endings.push_back({candidate, score});
        else duplicate->score = std::max(duplicate->score, score);
    }
    std::stable_sort(endings.begin(), endings.end(), [](const Ending& a, const Ending& b) {
        return a.score > b.score;
    });
    const int variation = std::min(request.variation, int(endings.size()) - 1);
    return stamp(endings[variation].row, request.seed, continueV1, "Continue");
}

int sourceStep(const FillRequest& request, int step) {
    const int size = request.last - request.first + 1;
    const int offset = (step - request.first) % size;
    return request.first + (offset < 0 ? offset + size : offset);
}

FillResult answerFill(const Pattern& pattern, const FillRequest& request, const Row& original,
                      const Row& source, const Row* example) {
    if (!request.count) return {original, true, "No hits requested"};
    const Phrase call = phrase(source, request);
    if (!call.count) return {original, true, "Answer waits for a source hit"};
    const Phrase taught = example ? phrase(*example, request) : Phrase{};
    const Row& contour = taught.count ? *example : source;
    const Phrase& shape = taught.count ? taught : call;
    const int length = pattern.length[request.part];
    Row row = clearDestination(pattern, request, original);
    std::mt19937 random{std::uint32_t(request.seed)};
    std::array<int, steps> positions{};
    int count = 0;
    while (count < request.count) {
        int step = -1, bestScore = -1;
        for (int i = request.from; i <= request.to; ++i) {
            const int heard = sourceStep(request, i);
            if (source.hit[heard] || pattern.pin[request.part][i] ||
                !spaced(row, length, i, request.spacing)) continue;
            const bool afterCall = source.hit[sourceStep(request, i - 1)] != 0;
            const bool beforeCall = source.hit[sourceStep(request, i + 1)] != 0;
            const int score = 5 * afterCall + 3 * beforeCall + draw(random, 12);
            if (score > bestScore) {
                step = i;
                bestScore = score;
            }
        }
        if (step < 0) break;
        row.hit[step] = 1;
        positions[count++] = step;
    }
    if (!count) return {original, true, "No open source gap for Answer"};
    std::sort(positions.begin(), positions.begin() + count);
    const int anchor = (request.low + request.high) / 2;
    const int first = request.variation % shape.count;
    for (int i = 0; i < count; ++i) {
        const int sourceHit = shape.at[(first + i) % shape.count];
        const int offset = pitched(request.source) ? contour.note[sourceHit] - contour.note[shape.at[first]] : 0;
        const int note = std::clamp(anchor + offset, request.low, request.high);
        addHit(row, request.part, positions[i], note, pitched(request.source) ? contour.gate[sourceHit] : 4);
    }
    return stamp(row, request.seed, answerV1, "Answer");
}

} // namespace

FillResult fill(const Pattern& pattern, const FillRequest& request, const Row* example) {
    if (!in(request.part, Kick, Answer)) return {{}, false, "Invalid destination track"};
    const Row original = pattern.row(request.part);
    if (!in(request.source, Kick, Answer)) return {original, false, "Invalid source track"};
    if (!in(pattern.length[request.part], 1, steps) ||
        !in(pattern.length[request.source], 1, steps) ||
        !in(request.from, 0, request.to) || request.to >= pattern.length[request.part] ||
        !in(request.first, 0, request.last) || request.last >= pattern.length[request.source])
        return {original, false, "Selection outside the active track length"};

    const Row source = pattern.row(request.source);
    if (request.mode == FillMode::Repeat) {
        if (!validSource(source, request)) return {original, false, "Invalid source steps"};
        return stamp(repeat(pattern, request, source, original), 0, repeatV1, "Repeat");
    }
    if (request.mode != FillMode::Random && request.mode != FillMode::Continue &&
        request.mode != FillMode::Answer) return {original, false, "Invalid fill mode"};
    if (!request.gen) return {original, false, "Enable GEN for this fill"};
    if (!in(request.spacing, 1, steps) || !in(request.low, 24, 72) ||
        !in(request.high, request.low, 72) || request.seed < 0 || !in(request.variation, 0, 2))
        return {original, false, "Invalid spacing, pitch range, seed or variation"};
    if (request.mode != FillMode::Continue && !in(request.count, 0, steps))
        return {original, false, "Invalid hit count"};
    if (request.mode == FillMode::Random) return randomFill(pattern, request, original);
    if (!validSource(source, request) || (example && !validSource(*example, request)))
        return {original, false, "Invalid source or example steps"};
    if (request.mode == FillMode::Answer) return answerFill(pattern, request, original, source, example);
    if (request.landing && !in(request.landing, 24, 72))
        return {original, false, "Invalid landing note"};
    return continueFill(pattern, request, original, source, example);
}

} // namespace emx
