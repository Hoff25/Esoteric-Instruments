#pragma once

#include "Engine.h"

#include <juce_audio_devices/juce_audio_devices.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>

namespace callsign {

class Output final : private juce::AudioIODeviceCallback {
public:
    Output() = default;
    ~Output() override;

    bool open(juce::String name = {});
    void close();
    juce::StringArray devices();
    juce::String name() const { return deviceName; }
    juce::String error() const { return lastError; }
    bool ok() const;
    int rate() const { return sampleRate; }
    int frames() const { return bufferSize; }
    void tick();

    void publish(const Score&);
    void control(bool play, int bpm, int heat, int expression, int radio, int volume);
    int turn() const { return currentTurn.load(std::memory_order_relaxed); }
    float progress() const { return turnProgress.load(std::memory_order_relaxed); }
    float peak() const { return outputPeak.load(std::memory_order_relaxed); }

private:
    friend class Panel;
    void audioDeviceAboutToStart(juce::AudioIODevice*) override;
    void audioDeviceStopped() override;
    void audioDeviceError(const juce::String&) override;
    void audioDeviceIOCallbackWithContext(const float* const*, int, float* const*, int, int,
                                          const juce::AudioIODeviceCallbackContext&) override;

    std::unique_ptr<juce::AudioIODeviceType> deviceType;
    std::unique_ptr<juce::AudioIODevice> device;
    juce::String deviceName;
    juce::String lastError;
    int sampleRate = 0;
    int bufferSize = 0;

    static constexpr unsigned pending = 4;
    std::array<Score, 3> scores{};
    unsigned writeSlot = 0;
    std::atomic<unsigned> offeredSlot{1};
    unsigned readSlot = 2;
    bool haveScore = false;
    bool prepared = false;
    Engine engine;

    std::atomic<std::uint64_t> controls{0};
    std::atomic<bool> accepting{false};
    std::atomic<bool> lost{false};
    std::atomic<unsigned> callbackCount{0};
    unsigned lastCallbackCount = 0;
    double lastCallbackTime = 0;

    std::atomic<int> currentTurn{0};
    std::atomic<float> turnProgress{0.0f};
    std::atomic<float> outputPeak{0.0f};
};

} // namespace callsign
