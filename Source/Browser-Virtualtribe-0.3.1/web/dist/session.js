// SPDX-License-Identifier: AGPL-3.0-only
const VTSessions = (() => {
    'use strict';

    const [Kick, Open, Closed, Bass, Snare, Answer, Accent] = [0, 1, 2, 3, 4, 5, 6];
    const voices = 6;
    const steps = 64;
    const userBase = 13;
    const userCount = 32;
    const soundKeys = ['source', 'pitch', 'first', 'last', 'fade', 'gain',
        'insert', 'amount', 'delay', 'room'];
    const magic = 0x31584945;
    const schema = 3;
    const soundRevision = 1;
    const baseBytes = 9812;
    const maxName = 1024;
    const minRate = 8000;
    const maxRate = 192000;
    const maxSeconds = 8;
    const maxAssets = 8;
    const ceiling = baseBytes + maxAssets * (16 + maxName + maxRate * maxSeconds * 4);
    const encoder = new TextEncoder();
    const decoder = new TextDecoder('utf-8', { fatal: true, ignoreBOM: true });

    const fill = (length, value = 0) => Array(length).fill(value);
    const make = (length, factory) => Array.from({ length }, factory);
    const blankBank = () => fill(userCount, null);
    const blankSound = () => ({ source: 0, pitch: 0, first: 0, last: 1000, fade: 3,
        gain: 80, insert: 0, amount: 64, delay: 0, room: 0 });
    const blankPattern = () => ({
        steps: make(7, () => fill(steps)),
        note: fill(steps, 45), gate: fill(steps, 4), note2: fill(steps, 60), gate2: fill(steps, 4),
        level: fill(voices, 80), roll: fill(5), accent: fill(5), rollType: 3, strength: 64,
        cutoff: 72, resonance: 64, drive: 18, motion: 0,
        cutoff2: 72, resonance2: 64, drive2: 18, kickBody: 0,
        lane: { valid: 0, phase: 0, points: fill(16) },
        length: fill(voices, 16), division: fill(voices), pin: make(voices, () => fill(steps)),
        seed: fill(voices), method: fill(voices), sound: make(voices, blankSound), delaySteps: 3, size: 64
    });
    const blankSession = () => ({ patterns: make(2, blankPattern), tempo: 1500,
        tube: 15, trim: -12, slot: 0, mute: fill(voices) });

    function response() {
        const session = blankSession();
        const bassNotes = [45, 48, 52, 45];
        const answerNotes = [64, 60, 67, 64];
        for (const p of session.patterns) {
            p.level = [100, 48, 48, 48, 64, 38];
            p.kickBody = 96;
            for (let j = 0; j < 4; j++) {
                const i = 4 * j;
                p.steps[Kick][i] = p.steps[Bass][i] = 1;
                p.note[i] = bassNotes[j];
                p.gate[i] = j === 0 ? 17 : 12;
            }
        }
        const [first, second] = session.patterns;
        first.motion = 1;
        first.steps[Closed][3] = first.steps[Closed][10] = 1;
        second.steps[Snare][4] = second.steps[Snare][12] = 1;
        second.roll[Closed] = 1;
        for (let j = 0; j < 4; j++) {
            const i = 4 * j + 2;
            first.steps[Open][i] = 1;
            second.steps[Closed][i] = second.steps[Answer][i] = 1;
            second.note2[i] = answerNotes[j];
        }
        return session;
    }

    function after16() {
        const session = response();
        const [p] = session.patterns;
        p.steps[Bass].fill(0, 0, 16);
        p.steps[Closed].fill(0, 0, 16);
        p.steps[Open].fill(0, 0, 16);
        for (const i of [2, 6, 10, 14]) p.steps[Closed][i] = 1;
        const notes = [33, 36, 40, 33, 36, 40];
        [0, 3, 6, 8, 11, 14].forEach((i, j) => {
            p.steps[Bass][i] = 1;
            p.note[i] = notes[j];
            p.gate[i] = i % 8 === 6 ? 4 : 8;
        });
        p.length[Closed] = 15;
        p.sound[Closed].source = 3;
        p.length[Snare] = 7;
        p.division[Snare] = 1;
        p.steps[Snare][0] = 1;
        p.sound[Snare].source = 11;
        p.sound[Snare].delay = 59;
        p.sound[Snare].room = 30;
        p.level[Snare] = 48;
        p.sound[Answer].room = 36;
        p.level[Answer] = 46;
        p.pin[Answer][14] = p.pin[Answer][15] = 1;
        return session;
    }

    function nightRelay() {
        const session = blankSession();
        const melody = [[45, 48, 52, 45], [57, 52, 55, 48]];
        for (let slot = 0; slot < 2; slot++) {
            const p = session.patterns[slot];
            for (let j = 0; j < 4; j++) {
                const i = j * 4;
                p.steps[Kick][i] = p.steps[Bass][i] = 1;
                p.steps[slot === 0 ? Open : Closed][i + 2] = 1;
                p.note[i] = melody[slot][j];
                p.gate[i] = j === 0 ? 17 : 12;
            }
        }
        const [p, b] = session.patterns;
        p.steps[Closed][3] = p.steps[Closed][10] = 1;
        p.motion = 1;
        b.steps[Accent][0] = b.steps[Accent][8] = 1;
        b.accent[Kick] = b.roll[Closed] = 1;
        return session;
    }

    function preset(index) {
        checkInt(index, 0, 3, 'preset');
        return [after16, response, nightRelay, blankSession][index]();
    }

    function checkInt(value, min, max, field) {
        if (!Number.isInteger(value) || value < min || value > max) {
            throw new Error(`Invalid ${field}`);
        }
    }

    function checkArray(value, length, field) {
        if (!Array.isArray(value) || value.length !== length) throw new Error(`Invalid ${field}`);
    }

    function checkInts(values, length, min, max, field) {
        checkArray(values, length, field);
        for (const value of values) checkInt(value, min, max, field);
    }

    function checkObject(value, field) {
        if (value === null || typeof value !== 'object' || Array.isArray(value)) {
            throw new Error(`Invalid ${field}`);
        }
    }

    function checkSession(session) {
        checkObject(session, 'session');
        checkInt(session.tempo, 200, 3000, 'tempo');
        checkInt(session.tube, 0, 100, 'tube');
        checkInt(session.trim, -60, 0, 'trim');
        checkInt(session.slot, 0, 1, 'slot');
        checkInts(session.mute, voices, 0, 1, 'mute');
        checkArray(session.patterns, 2, 'patterns');
        for (const p of session.patterns) {
            checkObject(p, 'pattern');
            checkArray(p.steps, 7, 'steps');
            for (const row of p.steps) checkInts(row, steps, 0, 1, 'steps');
            if (p.steps[Accent].slice(16).some(Boolean)) throw new Error('Invalid accent steps');
            checkInts(p.length, voices, 1, steps, 'length');
            checkInts(p.division, voices, 0, 4, 'division');
            checkInts(p.seed, voices, 0, 0x7fffffff, 'seed');
            checkInts(p.method, voices, 0, 0x7fffffff, 'method');
            checkArray(p.pin, voices, 'pin');
            for (const row of p.pin) checkInts(row, steps, 0, 1, 'pin');
            checkInts(p.note, steps, 24, 72, 'note');
            checkInts(p.gate, steps, 1, steps, 'gate');
            checkInts(p.note2, steps, 24, 72, 'note2');
            checkInts(p.gate2, steps, 1, steps, 'gate2');
            checkInts(p.level, voices, 0, 127, 'level');
            checkInts(p.roll, 5, 0, 1, 'roll');
            checkInts(p.accent, 5, 0, 1, 'accent');
            if (p.roll[Bass] || p.accent[Bass]) throw new Error('Invalid Bass drum switches');
            checkInt(p.rollType, 2, 4, 'rollType');
            checkInt(p.motion, 0, 2, 'motion');
            checkInt(p.delaySteps, 1, 8, 'delaySteps');
            for (const key of ['strength', 'cutoff', 'resonance', 'drive', 'cutoff2', 'resonance2',
                'drive2', 'kickBody', 'size']) checkInt(p[key], 0, 127, key);
            checkObject(p.lane, 'lane');
            checkInt(p.lane.valid, 0, 1, 'lane.valid');
            if (typeof p.lane.phase !== 'number' || !(p.lane.phase >= 0 && p.lane.phase < 1)) {
                throw new Error('Invalid lane.phase');
            }
            checkInts(p.lane.points, 16, 0, 127, 'lane.points');
            checkArray(p.sound, voices, 'sound');
            for (let i = 0; i < voices; i++) {
                const sound = p.sound[i];
                checkObject(sound, 'sound');
                const synth = i === Bass || i === Answer;
                checkInt(sound.source, 0, synth ? 0 : userBase + userCount - 1, 'sound.source');
                checkInt(sound.pitch, -24, 24, 'sound.pitch');
                checkInt(sound.first, 0, 999, 'sound.first');
                checkInt(sound.last, sound.first + 1, 1000, 'sound.last');
                checkInt(sound.fade, 0, 50, 'sound.fade');
                checkInt(sound.insert, 0, 2, 'sound.insert');
                for (const key of ['gain', 'amount', 'delay', 'room']) {
                    checkInt(sound[key], 0, 127, `sound.${key}`);
                }
            }
        }
    }

    function nameBytes(name) {
        if (typeof name !== 'string' || name.length < 1 || name.length > maxName ||
            /[\\/:\r\n\t\0]/.test(name)) throw new Error('Invalid sample name');
        const bytes = encoder.encode(name);
        if (bytes.length > maxName || decoder.decode(bytes) !== name) throw new Error('Invalid sample name');
        return bytes;
    }

    function checkSample(value) {
        if (!Number.isFinite(value) || Math.abs(value) > 1) throw new Error('Invalid sample value');
    }

    function checkAsset(asset) {
        checkObject(asset, 'sample asset');
        const name = nameBytes(asset.name);
        checkInt(asset.rate, minRate, maxRate, 'sample rate');
        if (!(asset.pcm instanceof Float32Array)) throw new Error('Invalid sample PCM');
        checkInt(asset.pcm.length, 1, maxSeconds * asset.rate, 'sample length');
        for (const value of asset.pcm) checkSample(value);
        return name;
    }

    function validate(session, bank = blankBank()) {
        checkSession(session);
        checkArray(bank, userCount, 'sample bank');
        for (const asset of bank) {
            if (asset !== null) checkAsset(asset);
        }
        return true;
    }

    function usedSlots(session) {
        const used = new Set();
        for (const p of session.patterns) {
            for (const sound of p.sound) {
                if (sound.source >= userBase) used.add(sound.source - userBase);
            }
        }
        return used;
    }

    // Keep the packed order aligned with VTM/app/SessionFile.cpp. Legacy fields
    // overwrite only the portion they stored, leaving all other defaults intact.
    function fields(session, version, io) {
        const legacy = version === 1;
        const count = version < 3 ? 16 : steps;
        const keys = (owner, list) => { for (const key of list) io(owner, key); };
        const row = (array, length) => { for (let i = 0; i < length; i++) io(array, i); };
        keys(session, ['tempo', 'tube', 'trim', 'slot']);
        row(session.mute, legacy ? 4 : voices);
        for (const p of session.patterns) {
            for (let i = 0; i < (legacy ? 5 : 7); i++) {
                row(p.steps[legacy && i === 4 ? Accent : i], count);
            }
            row(p.note, count);
            row(p.gate, count);
            row(p.level, legacy ? 4 : voices);
            row(p.roll, legacy ? 3 : 5);
            row(p.accent, legacy ? 3 : 5);
            keys(p, ['rollType', 'strength', 'cutoff', 'resonance', 'drive', 'motion']);
            io(p.lane, 'valid');
            io(p.lane, 'phase', true);
            row(p.lane.points, 16);
            if (!legacy) {
                row(p.note2, count);
                row(p.gate2, count);
                keys(p, ['cutoff2', 'resonance2', 'drive2', 'kickBody']);
            }
            if (version === 3) {
                for (let i = 0; i < voices; i++) {
                    for (const key of ['length', 'division', 'seed', 'method']) io(p[key], i);
                    row(p.pin[i], steps);
                    keys(p.sound[i], soundKeys);
                }
                keys(p, ['delaySteps', 'size']);
            }
        }
    }

    function checksum(bytes, length) {
        let hash = 2166136261;
        for (let i = 0; i < length; i++) hash = Math.imul(hash ^ bytes[i], 16777619);
        return hash >>> 0;
    }

    function asBytes(buffer) {
        if (buffer instanceof Uint8Array) return buffer;
        if (buffer instanceof ArrayBuffer) return new Uint8Array(buffer);
        throw new Error('Expected binary data');
    }

    const viewOf = bytes => new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);

    function decode(buffer) {
        const bytes = asBytes(buffer);
        const length = bytes.length;
        if (length < 1224 || length > ceiling) throw new Error('Invalid session size');
        const view = viewOf(bytes);
        const version = view.getInt32(4, true);
        const versionSize = (version === 1 && length === 1224) ||
            (version === 2 && length === 1824) || (version === 3 && length >= baseBytes);
        if (view.getUint32(0, true) !== magic || !versionSize ||
            view.getInt32(8, true) !== soundRevision) throw new Error('Invalid session header');
        const end = length - 4;
        if (checksum(bytes, end) !== view.getUint32(end, true)) throw new Error('Invalid session checksum');

        let pos = 12;
        function readInt() {
            const value = view.getInt32(pos, true);
            pos += 4;
            return value;
        }
        const session = blankSession();
        fields(session, version, (owner, key, double = false) => {
            if (double) {
                owner[key] = view.getFloat64(pos, true);
                pos += 8;
            } else {
                owner[key] = readInt();
            }
        });
        checkSession(session);
        const used = usedSlots(session);
        const bank = blankBank();
        const count = version === 3 ? readInt() : 0;
        checkInt(count, 0, maxAssets, 'sample count');
        for (let i = 0; i < count; i++) {
            if (end - pos < 16) throw new Error('Truncated sample header');
            const slot = readInt();
            const rate = readInt();
            const frames = readInt();
            const nameLength = readInt();
            if (!used.has(slot) || bank[slot] !== null) throw new Error('Invalid sample slot');
            checkInt(rate, minRate, maxRate, 'sample rate');
            checkInt(frames, 1, maxSeconds * rate, 'sample length');
            checkInt(nameLength, 1, maxName, 'sample name length');
            if (end - pos < nameLength + frames * 4) throw new Error('Truncated sample');
            const name = decoder.decode(bytes.subarray(pos, pos + nameLength));
            nameBytes(name);
            pos += nameLength;
            const pcm = new Float32Array(frames);
            for (let j = 0; j < frames; j++, pos += 4) {
                const value = view.getFloat32(pos, true);
                checkSample(value);
                pcm[j] = value;
            }
            bank[slot] = { name, rate, pcm };
        }
        if (pos !== end) throw new Error('Unexpected data in session');
        return { session, bank };
    }

    function encode(session, bank = blankBank()) {
        checkSession(session);
        checkArray(bank, userCount, 'sample bank');
        const used = usedSlots(session);
        const assets = [];
        let size = baseBytes;
        for (let slot = 0; slot < userCount; slot++) {
            if (!used.has(slot)) continue;
            const asset = bank[slot];
            if (!asset) throw new Error(`Missing sample for source ${slot + userBase}`);
            const name = checkAsset(asset);
            size += 16 + name.length + asset.pcm.length * 4;
            assets.push({ slot, asset, name });
        }
        const bytes = new Uint8Array(size);
        const view = viewOf(bytes);
        let pos = 0;
        function writeInt(value) {
            view.setInt32(pos, value, true);
            pos += 4;
        }
        writeInt(magic);
        writeInt(schema);
        writeInt(soundRevision);
        fields(session, schema, (owner, key, double = false) => {
            if (double) {
                view.setFloat64(pos, owner[key], true);
                pos += 8;
            } else {
                writeInt(owner[key]);
            }
        });
        writeInt(assets.length);
        for (const { slot, asset, name } of assets) {
            writeInt(slot);
            writeInt(asset.rate);
            writeInt(asset.pcm.length);
            writeInt(name.length);
            bytes.set(name, pos);
            pos += name.length;
            for (const value of asset.pcm) {
                view.setFloat32(pos, value, true);
                pos += 4;
            }
        }
        view.setUint32(pos, checksum(bytes, pos), true);
        return bytes;
    }

    function importWav(buffer, name) {
        const bytes = asBytes(buffer);
        const length = bytes.length;
        if (length < 12 || length > 16 * 1024 * 1024) throw new Error('Invalid WAV size');
        const view = viewOf(bytes);
        const u32 = pos => view.getUint32(pos, true);
        const u16 = pos => view.getUint16(pos, true);
        if (u32(0) !== 0x46464952 || u32(4) !== length - 8 || u32(8) !== 0x45564157) {
            throw new Error('Invalid RIFF/WAVE header');
        }
        let fmt = 0;
        let fmtLength = 0;
        let samples = 0;
        let dataLength = 0;
        for (let pos = 12; pos < length;) {
            if (length - pos < 8) throw new Error('Truncated WAV chunk header');
            const id = u32(pos);
            const size = u32(pos + 4);
            pos += 8;
            const padded = size + (size & 1);
            if (length - pos < padded) throw new Error('Truncated WAV chunk');
            if (id === 0x20746d66) { // fmt
                if (fmt || size < 16) throw new Error('Invalid WAV format chunk');
                fmt = pos;
                fmtLength = size;
            } else if (id === 0x61746164) { // data
                if (samples || !size) throw new Error('Invalid WAV data chunk');
                samples = pos;
                dataLength = size;
            }
            pos += padded;
        }
        if (!fmt || !samples ||
            (fmtLength !== 16 && (fmtLength < 18 || u16(fmt + 16) + 18 !== fmtLength))) {
            throw new Error('Missing or malformed WAV chunks');
        }

        let format = u16(fmt);
        const channels = u16(fmt + 2);
        const rate = u32(fmt + 4);
        const bits = u16(fmt + 14);
        if (format === 0xfffe) {
            const guidTail = [0, 0, 0, 0, 16, 0, 128, 0, 0, 170, 0, 56, 155, 113];
            if (fmtLength < 40 || u16(fmt + 18) !== bits ||
                guidTail.some((value, i) => bytes[fmt + 26 + i] !== value)) {
                throw new Error('Invalid extensible WAV format');
            }
            format = u16(fmt + 24);
        }
        const integer = format === 1 && [16, 24, 32].includes(bits);
        const float = format === 3 && bits === 32;
        if ((!integer && !float) || (channels !== 1 && channels !== 2)) {
            throw new Error('Use mono or stereo WAV with 16/24/32-bit PCM or 32-bit float');
        }
        const width = bits / 8;
        const stride = channels * width;
        if (u16(fmt + 12) !== stride || u32(fmt + 8) !== rate * stride || dataLength % stride) {
            throw new Error('Invalid WAV alignment or byte rate');
        }
        const frames = dataLength / stride;
        checkInt(rate, minRate, maxRate, 'WAV sample rate');
        checkInt(frames, 1, rate * maxSeconds, 'WAV length (maximum 8 seconds)');
        nameBytes(name);

        function readSample(pos) {
            if (float) {
                const value = view.getFloat32(pos, true);
                checkSample(value);
                return value;
            }
            if (bits === 16) return view.getInt16(pos, true) / 32768;
            if (bits === 24) return (u16(pos) | (view.getInt8(pos + 2) << 16)) / 8388608;
            return view.getInt32(pos, true) / 2147483648;
        }
        const pcm = new Float32Array(frames);
        for (let i = 0, pos = samples; i < frames; i++, pos += stride) {
            const first = readSample(pos);
            pcm[i] = channels === 1 ? first : (first + readSample(pos + width)) / 2;
        }
        return { name, rate, pcm };
    }

    function wav(left, right = null, rate = 48000) {
        const channels = right === null ? 1 : 2;
        const stride = 3 * channels;
        const length = left?.length;
        const dataLength = length * stride;
        const padded = dataLength + (dataLength & 1);
        checkInt(rate, 1, Math.floor(0xffffffff / stride), 'WAV sample rate');
        checkInt(length, 0, Math.floor((0xffffffff - 37) / stride), 'WAV length');
        if (right !== null && right?.length !== length) throw new Error('Unequal WAV channel lengths');
        const bytes = new Uint8Array(44 + padded);
        const view = viewOf(bytes);
        view.setUint32(0, 0x46464952, true); // RIFF
        view.setUint32(4, 36 + padded, true);
        view.setUint32(8, 0x45564157, true); // WAVE
        view.setUint32(12, 0x20746d66, true); // fmt
        view.setUint32(16, 16, true);
        view.setUint16(20, 1, true);
        view.setUint16(22, channels, true);
        view.setUint32(24, rate, true);
        view.setUint32(28, rate * stride, true);
        view.setUint16(32, stride, true);
        view.setUint16(34, 24, true);
        view.setUint32(36, 0x61746164, true); // data
        view.setUint32(40, dataLength, true);
        let pos = 44;
        function writeSample(sample) {
            if (!Number.isFinite(sample)) throw new Error('Nonfinite WAV output sample');
            const word = Math.sign(sample) * Math.round(Math.min(Math.abs(sample), 1) * 8388607);
            view.setUint16(pos, word, true);
            bytes[pos + 2] = word >> 16;
            pos += 3;
        }
        for (let i = 0; i < length; i++) {
            writeSample(left[i]);
            if (right !== null) writeSample(right[i]);
        }
        return bytes;
    }

    const crcTable = make(256, (_, index) => {
        let crc = index;
        for (let bit = 0; bit < 8; bit++) crc = (crc >>> 1) ^ ((crc & 1) ? 0xedb88320 : 0);
        return crc;
    });

    function crc32(bytes) {
        let crc = 0xffffffff;
        for (const value of bytes) crc = (crc >>> 8) ^ crcTable[(crc ^ value) & 255];
        return (crc ^ 0xffffffff) >>> 0;
    }

    function zip(entries) {
        if (!Array.isArray(entries) || entries.length > 65535) throw new Error('Invalid ZIP entry list');
        const files = [];
        let dataSize = 0;
        let directorySize = 0;
        for (const entry of entries) {
            checkObject(entry, 'ZIP entry');
            if (typeof entry.name !== 'string' || !entry.name || entry.name.includes('\0')) {
                throw new Error('Invalid ZIP entry name');
            }
            const name = encoder.encode(entry.name);
            checkInt(name.length, 1, 65535, 'ZIP entry name length');
            const data = typeof entry.data === 'string' ? encoder.encode(entry.data) : entry.data;
            if (!(data instanceof Uint8Array)) throw new Error('Invalid ZIP entry data');
            files.push({ name, data, offset: dataSize });
            dataSize += 30 + name.length + data.length;
            directorySize += 46 + name.length;
        }
        const size = dataSize + directorySize + 22;
        if (size > 0xffffffff) throw new Error('ZIP32 size limit exceeded');
        const bytes = new Uint8Array(size);
        const view = viewOf(bytes);
        const u16 = (pos, value) => view.setUint16(pos, value, true);
        const u32 = (pos, value) => view.setUint32(pos, value, true);

        // The metadata has the same layout in both headers, at different offsets.
        function metadata(pos, file, crc) {
            u16(pos, 20); // version needed
            u16(pos + 2, 0x0800); // UTF-8 filenames
            u16(pos + 8, 33); // DOS date, 1980-01-01
            u32(pos + 10, crc);
            u32(pos + 14, file.data.length);
            u32(pos + 18, file.data.length);
            u16(pos + 22, file.name.length);
        }

        let directory = dataSize;
        for (const file of files) {
            const crc = crc32(file.data);
            u32(file.offset, 0x04034b50);
            metadata(file.offset + 4, file, crc);
            bytes.set(file.name, file.offset + 30);
            bytes.set(file.data, file.offset + 30 + file.name.length);

            u32(directory, 0x02014b50);
            u16(directory + 4, 20); // version made by
            metadata(directory + 6, file, crc);
            u32(directory + 42, file.offset);
            bytes.set(file.name, directory + 46);
            directory += 46 + file.name.length;
        }
        u32(directory, 0x06054b50);
        u16(directory + 8, files.length);
        u16(directory + 10, files.length);
        u32(directory + 12, directorySize);
        u32(directory + 16, dataSize);
        return bytes;
    }

    return { decode, encode, validate, preset, importWav, wav, zip };
})();
