// SPDX-License-Identifier: AGPL-3.0-only
const VTFill = (() => {
    'use strict';

    const steps = 64;
    const bass = 3, answer = 5, accent = 6;
    const repeatMode = 0, randomMode = 1, continueMode = 2, answerMode = 3;
    const repeatV1 = 1, randomV1 = 2, continueV1 = 3, answerV1 = 4;
    const continueRepeatV1 = 5;
    const defaults = {
        mode: repeatMode, part: bass, source: bass,
        first: 0, last: 7, from: 8, to: 15,
        count: 3, spacing: 2, low: 36, high: 64,
        landing: 0, seed: 1, variation: 0, replace: false, gen: false
    };

    function inRange(value, first, last) {
        return Number.isInteger(value) && value >= first && value <= last;
    }

    function pitched(part) {
        return part === bass || part === answer;
    }

    function row(pattern, part) {
        const hit = Array(steps).fill(0);
        const note = Array(steps).fill(0);
        const gate = Array(steps).fill(0);
        if (!inRange(part, 0, answer)) return { hit, note, gate, seed: 0, method: 0 };

        const notes = part === answer ? pattern.note2 : pattern.note;
        const gates = part === answer ? pattern.gate2 : pattern.gate;
        for (let i = 0; i < steps; i++) {
            hit[i] = pattern.steps[part][i] & 255;
            note[i] = notes[i] & 255;
            gate[i] = gates[i] & 255;
        }
        return { hit, note, gate, seed: pattern.seed[part], method: pattern.method[part] };
    }

    function apply(pattern, part, kept) {
        if (!inRange(part, 0, answer)) return;
        pattern.seed[part] = kept.seed;
        pattern.method[part] = kept.method;
        const notes = part === answer ? pattern.note2 : pattern.note;
        const gates = part === answer ? pattern.gate2 : pattern.gate;
        for (let i = 0; i < steps; i++) {
            pattern.steps[part][i] = kept.hit[i];
            if (pitched(part)) {
                notes[i] = kept.note[i];
                gates[i] = kept.gate[i];
            }
        }
    }

    function copyRow(original) {
        return {
            hit: original.hit.slice(), note: original.note.slice(), gate: original.gate.slice(),
            seed: original.seed, method: original.method
        };
    }

    function validSource(source, request) {
        for (let i = request.first; i <= request.last; i++) {
            if (!inRange(source.hit[i], 0, 1)) return false;
            if (pitched(request.source) &&
                (!inRange(source.note[i], 24, 72) || !inRange(source.gate[i], 1, 64))) return false;
        }
        return true;
    }

    function result(row, ok, message) {
        return { ok, message, row };
    }

    function stamp(row, seed, method, message) {
        row.seed = seed;
        row.method = method;
        return result(row, true, message);
    }

    function repeat(pattern, request, source, row) {
        const size = request.last - request.first + 1;
        for (let i = request.from; i <= request.to; i++) {
            if (pattern.pin[request.part][i] || (!request.replace && row.hit[i])) continue;
            const j = request.first + (i - request.from) % size;
            row.hit[i] = source.hit[j];
            if (pitched(request.part) && pitched(request.source)) {
                row.note[i] = source.note[j];
                row.gate[i] = source.gate[j];
            }
        }
        return row;
    }

    function clearDestination(pattern, request, original) {
        const destination = copyRow(original);
        if (request.replace) {
            for (let i = request.from; i <= request.to; i++) {
                if (!pattern.pin[request.part][i]) destination.hit[i] = 0;
            }
        }
        return destination;
    }

    function spaced(row, length, step, spacing) {
        const first = Math.max(0, step - spacing + 1);
        const last = Math.min(length - 1, step + spacing - 1);
        for (let i = first; i <= last; i++) {
            if (row.hit[i]) return false;
        }
        return true;
    }

    function addHit(row, part, step, note, gate) {
        row.hit[step] = 1;
        if (pitched(part)) {
            row.note[step] = note;
            row.gate[step] = gate;
        }
    }

    function seededDraw(seed) {
        // Match std::mt19937 and Fill.cpp's multiply-high draw mapping.
        const size = 624;
        const state = new Uint32Array(size);
        state[0] = seed;
        for (let i = 1; i < size; i++) {
            const previous = state[i - 1];
            state[i] = Math.imul(1812433253, previous ^ (previous >>> 30)) + i;
        }
        let next = size;
        return count => {
            if (next === size) {
                for (let i = 0; i < size; i++) {
                    const bits = (state[i] & 0x80000000) | (state[(i + 1) % size] & 0x7fffffff);
                    state[i] = state[(i + 397) % size] ^ (bits >>> 1) ^ ((bits & 1) ? 0x9908b0df : 0);
                }
                next = 0;
            }
            let value = state[next++];
            value ^= value >>> 11;
            value ^= (value << 7) & 0x9d2c5680;
            value ^= (value << 15) & 0xefc60000;
            value ^= value >>> 18;
            // Fill's counts are at most 128, so this product fits exactly in a Number.
            return Math.floor((value >>> 0) * count / 0x100000000);
        };
    }

    function randomFill(pattern, request, original) {
        if (!request.count) return result(original, true, 'No hits requested');
        const destination = clearDestination(pattern, request, original);
        const available = Array(steps).fill(false);
        const capacity = Array(steps + 1).fill(0);
        for (let i = request.to; i >= request.from; i--) {
            available[i] = !pattern.pin[request.part][i] &&
                spaced(destination, pattern.length[request.part], i, request.spacing);
            capacity[i] = capacity[i + 1];
            if (available[i]) {
                capacity[i] = Math.max(capacity[i], 1 + capacity[Math.min(steps, i + request.spacing)]);
            }
        }
        if (capacity[request.from] < request.count) {
            return result(original, false, 'Hit count and spacing do not fit');
        }

        const draw = seededDraw(request.seed);
        let start = request.from;
        for (let remaining = request.count; remaining; remaining--) {
            const choices = [];
            for (let i = start; i <= request.to; i++) {
                if (available[i] && capacity[Math.min(steps, i + request.spacing)] >= remaining - 1) {
                    choices.push(i);
                }
            }
            const i = choices[draw(choices.length)];
            const note = request.low + draw(request.high - request.low + 1);
            addHit(destination, request.part, i, note, destination.gate[i]);
            start = i + request.spacing;
        }
        return stamp(destination, request.seed, randomV1, 'Random');
    }

    function phrase(row, request) {
        const hits = [];
        for (let i = request.first; i <= request.last; i++) {
            if (row.hit[i]) hits.push(i);
        }
        return hits;
    }

    function advance(context, interval) {
        return { previous: context.last, last: interval };
    }

    function learn(pattern, request, source, hits, transitions) {
        const empty = { gap: 0, offset: 0 };
        let context = { previous: empty, last: empty };
        const synth = pitched(request.source);
        for (let i = 1; i < hits.length; i++) {
            const current = hits[i], previous = hits[i - 1];
            const interval = {
                gap: current - previous,
                offset: synth ? source.note[current] - source.note[previous] : 0
            };
            transitions.push({
                before: context,
                next: interval,
                gate: synth ? source.gate[current] : 4,
                accent: pattern.steps[accent][current % 16]
            });
            context = advance(context, interval);
        }
        return context;
    }

    function sameInterval(a, b) {
        return a.gap === b.gap && a.offset === b.offset;
    }

    function contextMatch(wanted, observed) {
        if (!wanted.last.gap || !sameInterval(wanted.last, observed.last)) return 0;
        return wanted.previous.gap && sameInterval(wanted.previous, observed.previous) ? 2 : 1;
    }

    function sameCells(a, b) {
        for (let i = 0; i < steps; i++) {
            if (a.hit[i] !== b.hit[i] || a.note[i] !== b.note[i] || a.gate[i] !== b.gate[i]) return false;
        }
        return true;
    }

    function clamp(note, request) {
        return Math.max(request.low, Math.min(request.high, note));
    }

    function continueFill(pattern, request, original, source, example) {
        const call = phrase(source, request);
        if (!call.length) return result(original, false, 'Add a source hit to continue');
        const transitions = [];
        const initialContext = learn(pattern, request, source, call, transitions);
        if (example) learn(pattern, request, example, phrase(example, request), transitions);
        if (transitions.length < 2) {
            return stamp(repeat(pattern, request, source, original), request.seed, continueRepeatV1,
                'Repeat fallback: add another source hit for Continue');
        }

        const base = clearDestination(pattern, request, original);
        const length = pattern.length[request.part], span = request.to - request.from + 1;
        const sourceSpan = request.last - request.first + 1;
        const expected = Math.max(1, Math.floor((span * call.length + Math.floor(sourceSpan / 2)) / sourceSpan));
        const first = call[0], last = call[call.length - 1];
        const preferredStart = request.from + first - request.first;
        const synthSource = pitched(request.source), synthDestination = pitched(request.part);
        let landing = request.landing;
        if (!landing) landing = !original.hit[0] && synthSource ? source.note[first] : original.note[0];
        const available = Array(steps).fill(false);
        const starts = [];
        for (let i = request.from; i <= request.to; i++) {
            available[i] = !pattern.pin[request.part][i] && spaced(base, length, i, request.spacing);
            if (available[i]) starts.push(i);
        }
        if (!starts.length) return result(original, false, 'No space for Continue');
        starts.sort((a, b) => Math.abs(a - preferredStart) - Math.abs(b - preferredStart));

        const draw = seededDraw(request.seed);
        const endings = [];
        for (let attempt = 0; attempt < 48; attempt++) {
            const candidate = copyRow(base);
            let context = initialContext;
            let step = starts[attempt % Math.min(4, starts.length)];
            const opening = transitions[draw(transitions.length)];
            let note = synthSource ? source.note[first] : original.note[step];
            if (attempt % 3 !== 0 && synthSource) note = source.note[last] + opening.next.offset;
            note = clamp(note, request);
            addHit(candidate, request.part, step, note, synthSource ? source.gate[first] : 4);
            let count = 1, score = -3 * Math.abs(step - preferredStart);

            while (step < request.to) {
                const choices = [];
                let bestMatch = -1;
                for (const transition of transitions) {
                    const next = step + transition.next.gap;
                    if (next > request.to || transition.next.gap < request.spacing || !available[next]) continue;
                    const match = contextMatch(context, transition.before);
                    if (match < bestMatch) continue;
                    if (match > bestMatch) choices.length = 0;
                    bestMatch = match;
                    choices.push(transition);
                }
                if (!choices.length) break;
                // Some candidates end early to leave room before the landing.
                if (count >= expected && attempt % 3 === 1) break;
                const chosen = choices[draw(choices.length)];
                step += chosen.next.gap;
                const desired = note + chosen.next.offset;
                note = clamp(desired, request);
                addHit(candidate, request.part, step, note, chosen.gate);
                context = advance(context, chosen.next);
                count++;
                score += bestMatch + (chosen.accent && pattern.steps[accent][step % 16] ? 2 : 0);
                if (synthDestination) score -= Math.abs(desired - note);
            }
            score -= 8 * Math.abs(expected - count);
            if (synthDestination) score -= 2 * Math.abs(landing - note);
            const duplicate = endings.find(ending => sameCells(candidate, ending.row));
            if (duplicate) duplicate.score = Math.max(duplicate.score, score);
            else endings.push({ row: candidate, score });
        }
        endings.sort((a, b) => b.score - a.score);
        const variation = Math.min(request.variation, endings.length - 1);
        return stamp(endings[variation].row, request.seed, continueV1, 'Continue');
    }

    function sourceStep(request, step) {
        const size = request.last - request.first + 1;
        const offset = (step - request.first) % size;
        return request.first + (offset < 0 ? offset + size : offset);
    }

    function answerFill(pattern, request, original, source, example) {
        if (!request.count) return result(original, true, 'No hits requested');
        const call = phrase(source, request);
        if (!call.length) return result(original, true, 'Answer waits for a source hit');
        const taught = example ? phrase(example, request) : [];
        const contour = taught.length ? example : source;
        const shape = taught.length ? taught : call;
        const length = pattern.length[request.part];
        const destination = clearDestination(pattern, request, original);
        const draw = seededDraw(request.seed);
        const positions = [];
        while (positions.length < request.count) {
            let step = -1, bestScore = -1;
            for (let i = request.from; i <= request.to; i++) {
                const heard = sourceStep(request, i);
                if (source.hit[heard] || pattern.pin[request.part][i] ||
                    !spaced(destination, length, i, request.spacing)) continue;
                const afterCall = source.hit[sourceStep(request, i - 1)] !== 0;
                const beforeCall = source.hit[sourceStep(request, i + 1)] !== 0;
                const score = 5 * afterCall + 3 * beforeCall + draw(12);
                if (score > bestScore) {
                    step = i;
                    bestScore = score;
                }
            }
            if (step < 0) break;
            destination.hit[step] = 1;
            positions.push(step);
        }
        if (!positions.length) return result(original, true, 'No open source gap for Answer');
        positions.sort((a, b) => a - b);
        const anchor = Math.floor((request.low + request.high) / 2);
        const first = request.variation % shape.length;
        const synth = pitched(request.source);
        for (let i = 0; i < positions.length; i++) {
            const sourceHit = shape[(first + i) % shape.length];
            const offset = synth ? contour.note[sourceHit] - contour.note[shape[first]] : 0;
            const note = clamp(anchor + offset, request);
            addHit(destination, request.part, positions[i], note, synth ? contour.gate[sourceHit] : 4);
        }
        return stamp(destination, request.seed, answerV1, 'Answer');
    }

    function make(pattern, options, example = null) {
        const request = { ...defaults, ...options };
        const original = row(pattern, request.part);
        if (!inRange(request.part, 0, answer)) return result(original, false, 'Invalid destination track');
        if (!inRange(request.source, 0, answer)) return result(original, false, 'Invalid source track');
        const length = pattern.length[request.part], sourceLength = pattern.length[request.source];
        if (!inRange(length, 1, steps) || !inRange(sourceLength, 1, steps) ||
            !inRange(request.to, 0, length - 1) || !inRange(request.from, 0, request.to) ||
            !inRange(request.last, 0, sourceLength - 1) || !inRange(request.first, 0, request.last)) {
            return result(original, false, 'Selection outside the active track length');
        }

        const source = row(pattern, request.source);
        if (request.mode === repeatMode) {
            if (!validSource(source, request)) return result(original, false, 'Invalid source steps');
            return stamp(repeat(pattern, request, source, original), 0, repeatV1, 'Repeat');
        }
        if (!inRange(request.mode, randomMode, answerMode)) return result(original, false, 'Invalid fill mode');
        if (!request.gen) return result(original, false, 'Enable GEN for this fill');
        if (!inRange(request.spacing, 1, steps) || !inRange(request.low, 24, 72) ||
            !inRange(request.high, request.low, 72) || !inRange(request.seed, 0, 2147483647) ||
            !inRange(request.variation, 0, 2)) {
            return result(original, false, 'Invalid spacing, pitch range, seed or variation');
        }
        if (request.mode !== continueMode && !inRange(request.count, 0, steps)) {
            return result(original, false, 'Invalid hit count');
        }
        if (request.mode === randomMode) return randomFill(pattern, request, original);
        if (!validSource(source, request) || (example && !validSource(example, request))) {
            return result(original, false, 'Invalid source or example steps');
        }
        if (request.mode === answerMode) return answerFill(pattern, request, original, source, example);
        if (request.landing !== 0 && !inRange(request.landing, 24, 72)) {
            return result(original, false, 'Invalid landing note');
        }
        return continueFill(pattern, request, original, source, example);
    }

    return { make, row, apply };
})();
