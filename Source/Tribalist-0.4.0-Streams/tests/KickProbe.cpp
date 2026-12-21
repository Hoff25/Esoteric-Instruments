// SPDX-License-Identifier: AGPL-3.0-only
#include "Engine.h"
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace emx;
namespace fs = std::filesystem;
constexpr int rate = 48000;
constexpr int barFrames = rate * 8 / 5; // Each sixteenth is 100 ms at 150 BPM.
constexpr int hitFrames = rate * 3 / 5;

Session baseline() {
    Session session{};
    session.slot = 0;
    session.tempo = 1500;
    session.trim = -12;
    Pattern& p = session.patterns[0];
    p.cutoff = 72;
    p.resonance = 64;
    p.drive = 18;
    return session;
}

void setLevels(Pattern& p, int kick, int other) {
    p.level[Kick] = kick;
    p.level[Open] = p.level[Closed] = p.level[Bass] = other;
}

Session originalPatternA() {
    Session session = baseline();
    Pattern& p = session.patterns[0];
    constexpr int notes[] = {45, 48, 52, 45};
    setLevels(p, 80, 80);
    for (int j = 0; j < 4; ++j) {
        const int step = 4 * j;
        p.steps[Kick][step] = p.steps[Bass][step] = 1;
        p.steps[Open][step + 2] = 1;
        p.note[step] = notes[j];
        p.gate[step] = j == 0 ? 17 : 12;
    }
    p.steps[Closed][3] = p.steps[Closed][10] = 1;
    p.motion = Smooth;
    return session;
}

Session singleHit(Part part, int note = 33) {
    Session session = baseline();
    Pattern& p = session.patterns[0];
    setLevels(p, 80, 80);
    p.steps[part][0] = 1;
    p.note[0] = note;
    p.gate[0] = 16; // Identical 400 ms gates for the two bass notes.
    return session;
}

void writeWav(const fs::path& path, const std::vector<float>& audio, bool dry) {
    static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559);
    std::ofstream out(path, std::ios::binary);
    out.exceptions(std::ios::failbit | std::ios::badbit);
    auto put = [&](std::uint32_t value, int bytes = 4) {
        for (int i = 0; i < bytes; ++i) out.put(char((value >> (8 * i)) & 255));
    };
    const int width = dry ? 4 : 3;
    const auto frames = static_cast<std::uint32_t>(audio.size());
    const auto bytes = frames * width;
    out << "RIFF"; put(36 + bytes + (dry ? 12 : 0));
    out << "WAVEfmt "; put(16);
    put(dry ? 3 : 1, 2); put(1, 2); put(rate); put(rate * width);
    put(width, 2); put(width * 8, 2);
    if (dry) {
        out << "fact"; put(4); put(frames);
    }
    out << "data"; put(bytes);
    for (float sample : audio) {
        if (!std::isfinite(sample)) throw std::runtime_error("Non-finite WAV sample");
        if (dry) {
            std::uint32_t bits;
            std::memcpy(&bits, &sample, sizeof(bits));
            put(bits);
        } else {
            if (std::abs(sample) >= 1) throw std::runtime_error("Output reached full scale");
            put(static_cast<std::uint32_t>(std::lround(8388607.0 * sample)), width);
        }
    }
    out.close();
}

void render(const fs::path& folder, const std::string& name, Session session,
            int frames, int tube, int kickBody) {
#if defined(VT_BODY)
    session.patterns[0].kickBody = kickBody;
#else
    if (kickBody != 0) throw std::runtime_error("This engine build only supports kick-body 0");
#endif
    std::vector<float> left(frames), right(frames), dry(frames);
    for (int setting : {0, tube}) {
        session.tube = setting;
        Engine engine;
        if (!engine.prepare(rate) || !engine.load(session) || !engine.apply({Op::Play}))
            throw std::runtime_error("Engine refused " + name);
        engine.process(left.data(), right.data(), frames, setting == 0 ? dry.data() : nullptr);
        if (engine.snapshot().fault || left != right)
            throw std::runtime_error("Unexpected engine output for " + name);
        writeWav(folder / (name + "_tube" + std::to_string(setting) + ".wav"), left, false);
    }
    // Float keeps the exact pre-tube level even if it exceeds PCM full scale.
    writeWav(folder / (name + "_pre_tube.wav"), dry, true);
    const Pattern& p = session.patterns[0];
    std::cout << name << " frames=" << frames
              << " levels=" << p.level[Kick] << ',' << p.level[Open] << ','
              << p.level[Closed] << ',' << p.level[Bass] << '\n';
}

void probe(const fs::path& folder, int tube, int kickBody) {
    fs::create_directories(folder);
    std::cout << "soundRevision=" << soundRevision << " rate=" << rate
              << " tempo=150 trim=-12 tube=" << tube << " kickBody=" << kickBody
              << " pattern=A_v0.1.0\n";
    render(folder, "hit_kick_80", singleHit(Kick), hitFrames, tube, kickBody);
    render(folder, "hit_open_hat_80", singleHit(Open), hitFrames, tube, kickBody);
    render(folder, "hit_closed_hat_80", singleHit(Closed), hitFrames, tube, kickBody);
    render(folder, "hit_bass_80_midi33", singleHit(Bass, 33), hitFrames, tube, kickBody);
    render(folder, "hit_bass_80_midi69", singleHit(Bass, 69), hitFrames, tube, kickBody);

    Session a = originalPatternA();
    render(folder, "A_defaults_80", a, 2 * barFrames, tube, kickBody);
    for (Part part : {Kick, Open, Closed, Bass}) {
        constexpr const char* names[] = {"kick", "open_hat", "closed_hat", "bass"};
        Session solo = a;
        // Keep both hat triggers so a silent hat still chokes the audible hat.
        for (int i = Kick; i <= Bass; ++i) solo.patterns[0].level[i] = i == part ? 80 : 0;
        render(folder, std::string("A_solo_") + names[part], solo, 2 * barFrames, tube, kickBody);
    }
    for (int other : {30, 38, 45}) {
        setLevels(a.patterns[0], 127, other);
        render(folder, "A_kick127_other" + std::to_string(other), a, 2 * barFrames, tube, kickBody);
    }
}

int parseSetting(const std::string& argument, const char* name, int min, int max) {
    std::size_t parsed = 0;
    const int value = std::stoi(argument, &parsed);
    if (parsed != argument.size() || value < min || value > max)
        throw std::runtime_error(std::string("Invalid ") + name);
    return value;
}
} // namespace

int main(int argc, char** argv) {
    try {
        if (argc < 2 || argc > 4)
            throw std::runtime_error(
                "Usage: emx_kick_probe OUTPUT_DIRECTORY [tube-percent [kick-body]]");
        const int tube = argc >= 3 ? parseSetting(argv[2], "tube-percent", 1, 100) : 15;
        const int kickBody = argc == 4 ? parseSetting(argv[3], "kick-body", 0, 127) : 0;
        probe(argv[1], tube, kickBody);
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
