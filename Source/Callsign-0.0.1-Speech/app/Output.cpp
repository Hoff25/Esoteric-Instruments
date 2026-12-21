#include "Output.h"

#include <algorithm>
#include <cmath>
#include <type_traits>

namespace callsign {

static_assert(std::is_trivially_copyable_v<Score>);
static_assert(std::atomic<bool>::is_always_lock_free);
static_assert(std::atomic<unsigned>::is_always_lock_free);
static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
static_assert(std::atomic<int>::is_always_lock_free);
static_assert(std::atomic<float>::is_always_lock_free);

Output::~Output()
{
    close();
}

juce::StringArray Output::devices()
{
    if (!deviceType)
        deviceType.reset(juce::AudioIODeviceType::createAudioIODeviceType_WASAPI(juce::WASAPIDeviceMode::shared));
    if (!deviceType)
        return {};

    deviceType->scanForDevices();
    return deviceType->getDeviceNames(false);
}

bool Output::open(juce::String requested)
{
    close();
    lastError.clear();

    const auto names = devices();
    if (names.isEmpty()) {
        lastError = "No WASAPI output available.";
        return false;
    }

    if (requested.isEmpty())
        requested = names[deviceType->getDefaultDeviceIndex(false)];
    if (requested.isEmpty() || !names.contains(requested)) {
        lastError = "The selected audio output is unavailable.";
        return false;
    }

    device.reset(deviceType->createDevice(requested, {}));
    if (!device) {
        lastError = "Could not create the selected audio output.";
        return false;
    }

    juce::BigInteger outputs;
    outputs.setRange(0, 2, true);
    lastError = device->open({}, outputs, 0.0, 0);
    if (lastError.isNotEmpty() || !device->isOpen()) {
        if (lastError.isEmpty())
            lastError = "The audio output could not open.";
        close();
        return false;
    }

    sampleRate = juce::roundToInt(device->getCurrentSampleRate());
    bufferSize = device->getCurrentBufferSizeSamples();
    if (sampleRate <= 0 || bufferSize <= 0 || device->getActiveOutputChannels() != outputs) {
        lastError = "The audio output needs two active channels.";
        close();
        return false;
    }

    deviceName = requested;
    lastCallbackTime = juce::Time::getMillisecondCounterHiRes();
    accepting.store(true, std::memory_order_release);
    device->start(this);
    if (!ok()) {
        lastError = "The audio output could not start.";
        close();
        return false;
    }

    return true;
}

void Output::close()
{
    accepting.store(false, std::memory_order_release);
    if (device) {
        device->close();
        device.reset();
    }

    // WASAPI has joined its callback thread before close returns.
    prepared = false;
    lost.store(false);
    callbackCount.store(0, std::memory_order_relaxed);
    lastCallbackCount = 0;
    currentTurn.store(0, std::memory_order_relaxed);
    turnProgress.store(0.0f, std::memory_order_relaxed);
    outputPeak.store(0.0f, std::memory_order_relaxed);
    sampleRate = 0;
    bufferSize = 0;
    deviceName.clear();
}

bool Output::ok() const
{
    return device && !lost.load(std::memory_order_relaxed) && device->isPlaying();
}

void Output::tick()
{
    if (!device)
        return;

    const auto now = juce::Time::getMillisecondCounterHiRes();
    const auto count = callbackCount.load(std::memory_order_relaxed);
    if (count != lastCallbackCount) {
        lastCallbackCount = count;
        lastCallbackTime = now;
    }

    if (!ok() || now - lastCallbackTime > 2500.0) {
        lastError = "Audio output disconnected or stopped responding.";
        close();
    }
}

void Output::publish(const Score& score)
{
    // Each thread owns one slot. The atomic exchange transfers the third slot.
    scores[writeSlot] = score;
    writeSlot = offeredSlot.exchange(writeSlot | pending, std::memory_order_acq_rel) & ~pending;
}

void Output::control(bool play, int bpm, int heat, int expression, int radio, int volume)
{
    const auto percent = [](int value) {
        return static_cast<std::uint64_t>(std::clamp(value, 0, 100));
    };
    const auto tempo = static_cast<std::uint64_t>(std::clamp(bpm, 72, 180) - 72);
    const auto snapshot = static_cast<std::uint64_t>(play) | (tempo << 1)
                        | (percent(heat) << 8) | (percent(expression) << 15)
                        | (percent(radio) << 22) | (percent(volume) << 29);
    controls.store(snapshot, std::memory_order_relaxed);
}

void Output::audioDeviceAboutToStart(juce::AudioIODevice* starting)
{
    if (juce::roundToInt(starting->getCurrentSampleRate()) != sampleRate)
        lost.store(true, std::memory_order_relaxed);
}

void Output::audioDeviceStopped()
{
    if (accepting.load(std::memory_order_acquire))
        lost.store(true, std::memory_order_relaxed);
}

void Output::audioDeviceError(const juce::String&)
{
    lost.store(true, std::memory_order_relaxed);
}

void Output::audioDeviceIOCallbackWithContext(const float* const*, int, float* const* outputs,
                                              int channels, int size,
                                              const juce::AudioIODeviceCallbackContext&)
{
    if (size <= 0)
        return;

    const bool stereo = channels == 2 && outputs[0] && outputs[1];
    if (!stereo || !accepting.load(std::memory_order_acquire) || lost.load(std::memory_order_relaxed)) {
        for (int channel = 0; channel < channels; ++channel)
            if (outputs[channel])
                std::fill_n(outputs[channel], size, 0.0f);
        if (!stereo)
            lost.store(true, std::memory_order_relaxed);
        return;
    }

    const bool newScore = (offeredSlot.load(std::memory_order_relaxed) & pending) != 0;
    if (newScore) {
        readSlot = offeredSlot.exchange(readSlot, std::memory_order_acq_rel) & ~pending;
        haveScore = true;
    }

    if (!prepared)
        engine.prepare(sampleRate);
    if (haveScore && (!prepared || newScore))
        engine.setScore(scores[readSlot]);
    prepared = true;

    const auto snapshot = controls.load(std::memory_order_relaxed);
    const auto field = [snapshot](unsigned shift) {
        return static_cast<int>((snapshot >> shift) & 127);
    };
    engine.control((snapshot & 1) != 0, 72 + field(1), field(8), field(15), field(22), field(29));
    engine.render(outputs[0], outputs[1], size);

    float blockPeak = 0.0f;
    for (int i = 0; i < size; ++i)
        blockPeak = std::max(blockPeak, std::max(std::abs(outputs[0][i]), std::abs(outputs[1][i])));
    outputPeak.store(blockPeak, std::memory_order_relaxed);
    currentTurn.store(engine.turn(), std::memory_order_relaxed);
    turnProgress.store(engine.progress(), std::memory_order_relaxed);
    callbackCount.fetch_add(1, std::memory_order_relaxed);
}

} // namespace callsign
