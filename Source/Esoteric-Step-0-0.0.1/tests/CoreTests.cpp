// SPDX-License-Identifier: MIT
#include "SineSource.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>

void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
struct Event { std::size_t sample; bool running; float gain; };
std::vector<float> render(int rate, std::size_t block, bool zeroCalls) {
    ei::SineSource source;
    source.prepare(rate);
    const std::vector<Event> events {{0,false,0.1f},{123,true,0.1f},
        {1801,true,0.16f},{2003,false,0.16f},{2101,true,0.08f},
        {static_cast<std::size_t>(rate),false,0.08f}};
    std::vector<float> output(static_cast<std::size_t>(rate + rate / 10));
    std::size_t position = 0, eventIndex = 0;
    bool running = false; float gain = 0.1f;
    while (position < output.size()) {
        if (eventIndex < events.size() && position == events[eventIndex].sample) {
            running = events[eventIndex].running;
            gain = events[eventIndex++].gain;
        }
        source.setRunning(running); source.setGain(gain);
        const auto boundary = eventIndex < events.size() ? events[eventIndex].sample : output.size();
        const auto count = std::min({block, output.size() - position, boundary - position});
        if (zeroCalls) source.process(nullptr, 0);
        source.process(output.data() + position, count);
        position += count;
    }
    return output;
}
void writeWav(const std::vector<float>& audio, int rate) {
    std::ofstream file("step0-48000-mono.wav", std::ios::binary);
    auto u16 = [&](unsigned value) { file.put(static_cast<char>(value)); file.put(static_cast<char>(value >> 8)); };
    auto u32 = [&](unsigned value) { u16(value & 65535); u16(value >> 16); };
    const auto bytes = static_cast<unsigned>(audio.size() * 2);
    file.write("RIFF", 4); u32(36 + bytes); file.write("WAVEfmt ", 8);
    u32(16); u16(1); u16(1); u32(rate); u32(rate * 2); u16(2); u16(16);
    file.write("data", 4); u32(bytes);
    for (float sample : audio) u16(static_cast<unsigned short>(static_cast<short>(std::lround(sample * 32767.0f))));
    require(file.good(), "WAV output failed");
}
int main() {
    try {
        for (const int rate : {44100, 48000, 96000}) {
            const auto reference = render(rate, 1, false);
            for (const std::size_t block : {1, 32, 64, 257, 4096}) {
                const auto actual = render(rate, block, true);
                require(std::memcmp(reference.data(), actual.data(), reference.size() * sizeof(float)) == 0,
                        "Block partition or zero-call invariance failed");
            }
            for (std::size_t i = 0; i < reference.size(); ++i) {
                require(std::isfinite(reference[i]) && std::abs(reference[i]) <= 0.160001f, "Invalid sample or gain overshoot");
                if (i < 123 || i >= static_cast<std::size_t>(rate + rate / 100))
                    require(reference[i] == 0.0f, "Expected exact stopped silence");
                if (i) require(std::abs(reference[i] - reference[i-1]) < 0.011f, "Excessive sample discontinuity");
            }
            ei::SineSource source; source.prepare(rate); source.setRunning(true);
            std::vector<float> tone(static_cast<std::size_t>(rate * 2));
            source.process(tone.data(), tone.size());
            double squares = 0.0, peak = 0.0;
            std::vector<double> crossings;
            for (std::size_t i = rate; i < tone.size(); ++i) {
                squares += tone[i] * static_cast<double>(tone[i]);
                peak = std::max(peak, std::abs(static_cast<double>(tone[i])));
                if (tone[i-1] <= 0.0f && tone[i] > 0.0f)
                    crossings.push_back(static_cast<double>(i - 1) - tone[i-1] / static_cast<double>(tone[i] - tone[i-1]));
            }
            require(crossings.size() > 400, "Too few frequency crossings");
            const double frequency = (crossings.size() - 1) * rate / (crossings.back() - crossings.front());
            const double rms = std::sqrt(squares / rate);
            require(std::abs(frequency - 440.0) < 0.01, "Frequency tolerance failed");
            require(std::abs(peak - 0.1) < 0.0001, "Peak tolerance failed");
            require(std::abs(rms - 0.1 / std::sqrt(2.0)) < 0.00001, "RMS tolerance failed");
            source.setRunning(false);
            std::vector<float> stopped(static_cast<std::size_t>(rate / 100 + 10));
            source.process(stopped.data(), stopped.size());
            require(stopped.back() == 0.0f, "Stop ramp did not finish");
            std::cout << "PASS rate=" << rate << " frequency=" << frequency << " peak=" << peak
                      << " rms=" << rms << " partitions=1,32,64,257,4096 zero-calls=PASS\n";
            if (rate == 48000) writeWav(reference, rate);
        }
        std::cout << "All core contracts passed. WAV is an offline render, not a listening result.\n";
        return 0;
    } catch (const std::exception& e) { std::cerr << "FAIL: " << e.what() << '\n'; return 1; }
}
