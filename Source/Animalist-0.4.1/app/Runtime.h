// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "Engine.h"
#include "SessionFile.h"
#include <juce_audio_devices/juce_audio_devices.h>
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <optional>

namespace studio {
struct Metrics {
    std::uint64_t calls=0, frames=0, late=0, invalid=0, unexpected=0;
    int smallest=0, largest=0;
    double worstMs=0, maxLoad=0;
    std::uint64_t lateStarts=0;
    double worstGapMs=0;
};
struct BlockActivity;
class DiagnosticHistory;
struct View {
    emx::Snapshot state;
    std::uint64_t applied=0, rejected=0;
    float peak[2]{};
};
struct Message { emx::Command control; std::uint64_t epoch, serial; };
class Bridge {
public:
    // Single control producer, single render consumer. Owner switches only after stop/join.
    Bridge();
    void begin(int rate);
    void quiesced();
    bool submit(emx::Command cmd);
    bool sendInGeneration(emx::Command cmd, std::uint64_t epoch);
    void flush();
    void audio(float*,float*,int, float* dry=nullptr, BlockActivity* activity=nullptr) noexcept;
    const View& read();
    const View& view() const { return displayed; }
    bool replace(const emx::Session& s);
    bool running() const { return online; }
    bool pending() const { return held.has_value() || displayed.applied < lastSent; }
    bool overflowed() const { return overflow.load(std::memory_order_acquire); }
    std::uint64_t generation() const { return generationId; }
    std::uint64_t lost() const { return lostCount; }
    std::uint64_t refused() const { return refusedCount; }
    bool failed() const {return failure.load(std::memory_order_acquire);}
    void fault() noexcept {failure.store(true,std::memory_order_release);}
    emx::Engine& offlineEngine() { jassert(!online); return engine; }
private:
    friend struct Diagnostics;
    void publish() noexcept;
    emx::Engine engine;
    std::array<Message,256> queue{};
    std::atomic<unsigned> pushed{0}, popped{0};
    std::atomic<bool> panic{false}, overflow{false},failure{false};
    std::array<View,3> slots{};
    std::atomic<unsigned> middle{1};
    unsigned back=2, front=0;
    std::optional<emx::Command> held;
    bool online=false;
    std::uint64_t generationId=0, lastSent=0, lostCount=0, refusedCount=0;
    View displayed{}, live{};
};
struct Capabilities {juce::StringArray endpoints; int current=-1; juce::Array<double> rates; juce::Array<int> sizes;};
class Runtime final : private juce::AudioIODeviceCallback {
public:
    Runtime();
    ~Runtime() override;
    bool connect(juce::String deviceName={}, int rateHint=0, int bufferHint=0);
    void disconnect(bool lost=false);
    void tick();
    Capabilities query(juce::String name);
    bool replace(const emx::Session&,Bank bank={});
    Bank assets{}; // single producer; buffer lifetime extends past callback teardown
    // UI thread. Keep the first capture until explicitly released after save or discard.
    bool mark();
    bool hasMark() const;
    void discardMark();
    juce::String markReport() const;
    void setDiagnosticsEnabled(bool); // select while disconnected
    juce::String name, error;
    int rate=0, frames=0;
    bool silentTest=false;
    Metrics metrics{};
    Bridge link;
    bool connected() const {return endpoint!=nullptr && link.running();}
private:
    friend struct Diagnostics;
    friend bool runDiagnosticChecks(juce::String&);
    void beginHistory();
    bool diagnosticsEnabled=true;
    std::unique_ptr<DiagnosticHistory> history;
    // Both the real device and a synthetic endpoint enter the same callback lifetime.
    // For the live output, Exit is an empty inline function.
    template <class Exit>
    void protectedCallback(float* const* outputs,int channels,int framesInBlock,Exit exit) noexcept {
        inFlight.fetch_add(1,std::memory_order_acq_rel);
        renderBlock(outputs,channels,framesInBlock);
        exit();
        inFlight.fetch_sub(1,std::memory_order_release);
    }
    void renderBlock(float* const*,int,int) noexcept;
    void audioDeviceIOCallbackWithContext(const float* const*, int, float* const*, int, int,
                                          const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart(juce::AudioIODevice*) override;
    void audioDeviceStopped() override;
    void audioDeviceError(const juce::String&) override;
    void ensureType();
    std::unique_ptr<juce::AudioIODeviceType> type;
    std::unique_ptr<juce::AudioIODevice> endpoint;
    std::atomic<bool> accepting{false}, dropped{false};
    std::atomic<unsigned> inFlight{0};
    std::atomic<bool> waitingForExit{false};
    std::atomic<std::uint64_t> counter{0};
    std::uint64_t lastCount=0;
    double lastProgress=0;
};
}
