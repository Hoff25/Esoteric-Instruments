#pragma once

#include "Matrix.h"
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <algorithm>
#include <cmath>

namespace desktop {
using namespace juce;

struct Clip {
    String name;
    AudioBuffer<float> data;
    double rate = 48000;
    std::array<float, 128> waveform {};
    bool demo = false;
    static File demoPath() {
        return File::getSpecialLocation(File::currentExecutableFile)
            .getSiblingFile("FeedbackMatrix-demo.wav");
    }
    static std::unique_ptr<Clip> read(const File& file, bool isDemo) {
        auto stream = file.createInputStream();
        if (!stream) return {};
        WavAudioFormat format;
        std::unique_ptr<AudioFormatReader> reader(format.createReaderFor(stream.release(), true));
        if (!reader || !std::isfinite(reader->sampleRate) || reader->sampleRate < 8000
            || reader->sampleRate > 192000 || reader->numChannels < 1 || reader->numChannels > 2
            || reader->lengthInSamples < 1 || reader->lengthInSamples > reader->sampleRate * 120
            || reader->lengthInSamples > 12000000) return {};
        auto clip = std::make_unique<Clip>();
        clip->rate = reader->sampleRate;
        clip->name = isDemo ? "DEMO   /   150 BPM" : file.getFileNameWithoutExtension();
        clip->demo = isDemo;
        const int length = int(reader->lengthInSamples);
        clip->data.setSize(2, length);
        if (!reader->read(&clip->data, 0, length, 0, true, true)) return {};
        if (reader->numChannels == 1) clip->data.copyFrom(1,0,clip->data,0,0,length);
        for (int ch = 0; ch < 2; ++ch) {
            auto* samples = clip->data.getWritePointer(ch);
            for (int i = 0; i < length; ++i) {
                if (!std::isfinite(samples[i])) return {};
                samples[i] = std::clamp(samples[i], -1.f, 1.f);
                auto& bin = clip->waveform[std::size_t(i) * clip->waveform.size() / length];
                bin = std::max(bin, std::abs(samples[i]));
            }
        }
        return clip;
    }
};

// Only the message thread starts, stops and replaces the clip. Closing the
// device joins its callback before either the clip or DSP storage can change.
class Player final : public AudioIODeviceCallback {
public:
    fm::Mailbox messages;
    std::atomic<float> progress {0}, peakLeft {0}, peakRight {0};
    std::atomic<bool> interrupted {false};
    static_assert(std::atomic<float>::is_always_lock_free && std::atomic<bool>::is_always_lock_free);
    bool active() const { return device != nullptr; }
    bool live() const { return active() && !source; }
    ~Player() override { close(); }

    StringArray enumerateInputs() {
        if (!ensureType()) return {};
        return kind->getDeviceNames(true);
    }
    String start(const Clip* clip, const String& requestedInput, const fm::Settings& s) {
        close();
        if (!clip && requestedInput.isEmpty()) return "Select a WAV file or the demo first";
        if (!ensureType()) return "Windows shared audio is unavailable";
        const String out = kind->getDeviceNames(false)[kind->getDefaultDeviceIndex(false)];
        const String in = clip ? String() : requestedInput;
        if (out.isEmpty() || (!clip && !kind->getDeviceNames(true).contains(in)))
            return "Stereo device unavailable. Check your Windows devices";
        device.reset(kind->createDevice(out, in));
        if (!device) return "Cannot create the selected audio device";
        auto fail = [&](String reason) { close(); return reason; };
        BigInteger stereo;
        stereo.setRange(0, 2, true);
        if (device->getOutputChannelNames().size() < 2 || (!clip && device->getInputChannelNames().size() < 2))
            return fail("Use a stereo output and a two-channel input");
        const auto error = device->open(clip ? BigInteger() : stereo, stereo, 0, 0);
        if (error.isNotEmpty()) return fail(error);
        const double rate = device->getCurrentSampleRate();
        if (device->getActiveOutputChannels() != stereo
            || device->getActiveInputChannels() != (clip ? BigInteger() : stereo)
            || !(rate >= 8000 && rate <= 384000))
            return fail("Stereo channels or sample rate unavailable");
        prepare(clip, rate, s);
        device->start(this);
        if (!device->isPlaying()) return fail("Windows could not start audio");
        return {};
    }
    void close() {
        if (device) {
            device->stop();
            device->close();
            device.reset();
        }
        enabled = false;
        interrupted = false;
        source = nullptr;
        progress = peakLeft = peakRight = 0;
    }

    // Also used by the self-test, without constructing a device.
    void prepare(const Clip* clip, double rate, const fm::Settings& initial) {
        source = clip;
        position = 0;
        advance = clip ? clip->rate / rate : 1;
        fm::Settings discarded;
        messages.take(discarded);
        engine.prepare(rate, initial);
        interrupted = false;
        enabled = true;
    }
    void audioDeviceAboutToStart(AudioIODevice*) override {}
    void audioDeviceStopped() override { interrupted = true; }
    void audioDeviceError(const String&) override { interrupted = true; }

    void audioDeviceIOCallbackWithContext(const float* const* ins, int inCount,
                                         float* const* outs, int outCount, int count,
                                         const AudioIODeviceCallbackContext&) override {
        const ScopedNoDenormals noDenormals;
        if (!enabled || interrupted.load() || outCount != 2 || !outs[0] || !outs[1]
            || (!source && (inCount != 2 || !ins[0] || !ins[1]))) {
            for (int ch=0; ch<outCount; ++ch)
                if (outs[ch]) std::fill_n(outs[ch], count, 0.f);
            return;
        }
        fm::Settings latest;
        if (messages.take(latest)) engine.set(latest);
        float left = 0, right = 0;
        for (int i=0; i<count; ++i) {
            const auto v = engine.tick(source ? loop() : fm::Frame{ins[0][i], ins[1][i]});
            outs[0][i] = v.left;
            outs[1][i] = v.right;
            left = std::max(left, std::abs(v.left));
            right = std::max(right, std::abs(v.right));
        }
        if (source) progress.store(float(position / source->data.getNumSamples()), std::memory_order_relaxed);
        peakLeft.store(left, std::memory_order_relaxed);
        peakRight.store(right, std::memory_order_relaxed);
    }
private:
    friend int offlineCheck(const File&);
    bool ensureType() {
        if (!kind) kind.reset(AudioIODeviceType::createAudioIODeviceType_WASAPI(WASAPIDeviceMode::shared));
        if (!kind) return false;
        kind->scanForDevices();
        return true;
    }
    fm::Frame loop() noexcept {
        const int here = int(position);
        const int length = source->data.getNumSamples();
        const int next = (here + 1 == length) ? 0 : here + 1;
        const float frac = float(position - here);
        auto interpolate = [&](int ch) {
            const auto* x = source->data.getReadPointer(ch);
            return x[here] + frac * (x[next] - x[here]);
        };
        position += advance;
        if (position >= length) position -= std::floor(position / length) * length;
        return {interpolate(0), interpolate(1)};
    }
    const Clip* source = nullptr;
    fm::Matrix engine;
    std::unique_ptr<AudioIODeviceType> kind;
    std::unique_ptr<AudioIODevice> device;
    bool enabled = false;
    double position = 0, advance = 1;
};
} // namespace desktop
