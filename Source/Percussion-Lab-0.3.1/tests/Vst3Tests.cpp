// SPDX-License-Identifier: AGPL-3.0-only
// The built VST3 itself, loaded from its bundle by JUCE's plug-in host as a DAW loads it. PL_VST3 in the environment
// names another bundle, for example the dated copy. This is not Bitwig: that needs Bitwig.
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include "TestMain.h"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <functional>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

namespace {
using ei::perc::test::check;
using Audio = std::vector<float>;
constexpr double rate = 48000.0;
constexpr int block = 512;

struct Host final : juce::AudioPlayHead {
    bool playing = false;
    double ppq = 0.0, bpm = 150.0;
    juce::int64 sample = 0;
    juce::Optional<PositionInfo> getPosition() const override {
        PositionInfo info;
        info.setIsPlaying(playing);
        info.setPpqPosition(ppq);
        info.setPpqPositionOfLastBarStart(std::floor(ppq / 4.0) * 4.0);
        info.setTimeSignature(TimeSignature{4, 4});
        info.setBpm(bpm);
        info.setTimeInSamples(sample);
        return info;
    }
};

juce::File bundle() {
    const auto other = juce::SystemStats::getEnvironmentVariable("PL_VST3", {});
    return juce::File(other.isNotEmpty() ? other : juce::String(PL_VST3_PATH));
}

struct Plugin {
    juce::VST3PluginFormat format;
    std::unique_ptr<juce::AudioPluginInstance> instance;
    Host host;

    Plugin() {
        juce::OwnedArray<juce::PluginDescription> found;
        format.findAllTypesForFile(found, bundle().getFullPathName());
        check(found.size() == 1, "the bundle does not hold exactly one plug-in: " + bundle().getFullPathName().toStdString());
        juce::String error;
        instance = format.createInstanceFromDescription(*found[0], rate, block, error);
        check(instance != nullptr, "the plug-in does not load: " + error.toStdString());
        instance->setPlayHead(&host);
        instance->setRateAndBufferSizeDetails(rate, block);
        instance->prepareToPlay(rate, block);
    }
    ~Plugin() { if (instance) instance->releaseResources(); }

    Audio run(std::size_t total, int noteAt = -1, int note = 36) {
        Audio out;
        while (out.size() < total) {
            const int n = static_cast<int>(std::min<std::size_t>(block, total - out.size()));
            juce::AudioBuffer<float> audio(2, n);
            audio.clear();
            juce::MidiBuffer midi;
            if (const int at = noteAt - static_cast<int>(out.size()); noteAt >= 0 && at >= 0 && at < n) midi.addEvent(juce::MidiMessage::noteOn(10, note, 1.0f), at);
            instance->processBlock(audio, midi);
            for (int i = 0; i < n; ++i) {
                check(audio.getSample(0, i) == audio.getSample(1, i), "left and right differ");
                out.push_back(audio.getSample(0, i));
            }
            if (host.playing) host.ppq += n * host.bpm / (60.0 * rate);
            host.sample += n;
        }
        return out;
    }

    // Stops, lets everything fade and settle, and plays from quarter 'from'.
    Audio play(std::size_t total, double from = 0.0) {
        host.playing = false;
        run(48000);
        host.playing = true;
        host.ppq = from;
        return run(total);
    }

    juce::MemoryBlock save() {
        juce::MemoryBlock state;
        instance->getStateInformation(state);
        return state;
    }
    void load(const juce::MemoryBlock& state) { instance->setStateInformation(state.getData(), static_cast<int>(state.getSize())); }
};

// A pattern file as the state a host keeps for this plug-in.
juce::MemoryBlock hostState(const juce::XmlElement& pattern) {
    juce::MemoryBlock own, state;
    juce::AudioProcessor::copyXmlToBinary(pattern, own);
    juce::XmlElement wrapper("VST3PluginState");
    wrapper.createNewChildElement("IComponent")->addTextElement(own.toBase64Encoding());
    juce::AudioProcessor::copyXmlToBinary(wrapper, state);
    return state;
}

// The plug-in's own state text inside what the host saved.
std::unique_ptr<juce::XmlElement> patternIn(const juce::MemoryBlock& state) {
    const auto wrapper = juce::AudioProcessor::getXmlFromBinary(state.getData(), static_cast<int>(state.getSize()));
    check(wrapper != nullptr && wrapper->getChildByName("IComponent") != nullptr, "the host saved no component state");
    juce::MemoryBlock own;
    check(own.fromBase64Encoding(wrapper->getChildByName("IComponent")->getAllSubText()), "the saved state is unreadable");
    auto xml = juce::AudioProcessor::getXmlFromBinary(own.getData(), static_cast<int>(own.getSize()));
    check(xml != nullptr, "the saved state holds no pattern");
    return xml;
}

std::unique_ptr<juce::XmlElement> kitFile() {
    auto xml = juce::parseXML(juce::File(juce::String(PL_TEST_DATA) + "/reference-0.1.4/Full kit 150.perclab"));
    check(xml != nullptr, "missing Full kit 150");
    return xml;
}

Audio reference() {
    juce::WavAudioFormat format;
    auto stream = juce::File(juce::String(PL_TEST_DATA) + "/reference-0.1.4/Full kit 150.wav").createInputStream();
    check(stream != nullptr, "missing reference");
    std::unique_ptr<juce::AudioFormatReader> reader(format.createReaderFor(stream.release(), true));
    juce::AudioBuffer<float> audio(2, static_cast<int>(reader->lengthInSamples));
    reader->read(&audio, 0, audio.getNumSamples(), 0, true, true);
    return {audio.getReadPointer(0), audio.getReadPointer(0) + audio.getNumSamples()};
}

bool sameFrom(const Audio& a, const Audio& b, std::size_t from, std::size_t to) {
    return std::equal(a.begin() + static_cast<std::ptrdiff_t>(from), a.begin() + static_cast<std::ptrdiff_t>(to), b.begin() + static_cast<std::ptrdiff_t>(from));
}
bool silent(const Audio& a, std::size_t from) {
    return std::all_of(a.begin() + static_cast<std::ptrdiff_t>(from), a.end(), [](float v) { return v == 0.0f; });
}
constexpr std::size_t fade = 97; // Stop's 2 ms at 48 kHz, and the sample after it

void describesItself() {
    Plugin p;
    const auto d = p.instance->getPluginDescription();
    std::cout << "  " << d.name << " " << d.version << " by " << d.manufacturerName << ", " << d.category << ", from " << bundle().getFullPathName() << '\n';
    check(d.name == "PERCUSSION LAB" && d.isInstrument && d.version == PL_VERSION, "unexpected name, kind or version");
    check(p.instance->getTotalNumInputChannels() == 0 && p.instance->getTotalNumOutputChannels() == 2 && p.instance->acceptsMidi(), "unexpected buses");
}

// The host's transport, tempo and position, against PROJECT MANAGER's 0.1.4 render of Full kit 150.
void followsTheHost() {
    const auto dry = reference();
    Plugin p;
    p.load(hostState(*kitFile()));
    check(silent(p.run(24000), 0), "the plug-in plays while the host stands still");
    check(p.play(dry.size()) == dry, "following the host at 150 BPM is not the reference");

    p.host.playing = false;
    const auto stopped = p.run(9000);
    check(stopped[0] != 0.0f && silent(stopped, fade), "the host's Stop does not fade to silence");
    p.play(30000, 2.0);
    p.host.ppq = 0.0; // loop back while playing
    check(sameFrom(p.run(60000), dry, fade, 60000), "a loop back to the start is not the start of the reference");

    // Half the tempo: step 2 of the kit is empty, so step 1 rings alone and step 3's hat comes twice as late.
    p.host.bpm = 75.0;
    const auto slow = p.play(19200 + 4800);
    check(sameFrom(slow, dry, 0, 9600) && !sameFrom(slow, dry, 9600, 9700), "the steps do not follow the host's tempo");

    p.host.playing = false;
    p.run(48000);
    const auto note = p.run(9600, 100);
    check(silent(Audio(note.begin(), note.begin() + 100), 0) && note[110] != 0.0f, "a MIDI note does not play its row while the host stands still");
}

// Every row's MIDI note on the first sample of a start, a seek or a loop sounds as it does while the host stands still.
void notesOnTheFirstSample() {
    auto file = kitFile();
    std::vector<int> notes;
    for (auto* row : file->getChildIterator()) {
        row->setAttribute("steps", "................");
        notes.push_back(row->getIntAttribute("note"));
    }
    Plugin p;
    p.load(hostState(*file));
    int cut = 0, trials = 0;
    for (const int note : notes) {
        p.host.playing = false;
        p.run(48000);
        const auto idle = p.run(4096, 0, note);
        check(!silent(idle, fade), "test setup: the note is silent");
        for (const char* arrival : {"start", "seek", "loop", "continuous"})
            for (const int offset : {0, 1, 127}) {
                const std::string how = arrival;
                p.play(how == "start" ? 0 : 2048);
                if (how == "seek") p.host.ppq = 6.0;
                if (how == "loop") p.host.ppq = 0.0;
                const auto out = p.run(4096 + static_cast<std::size_t>(offset), offset, note);
                ++trials;
                if (std::equal(idle.begin(), idle.end(), out.begin() + offset)) continue;
                if (cut++ < 6) std::cout << "  FAIL: note " << note << " at sample " << offset << " of a " << how << '\n';
            }
    }
    std::cout << "  " << cut << " of " << trials << " MIDI notes differ from the same note while the host stands still\n";
    check(cut == 0, "a MIDI note is cut where the host starts or jumps");
}

// Master settings and all eight rows survive the host's save and reopen, and bypass gives the dry kit back.
void savesAndReopens() {
    const auto dry = reference();
    auto file = kitFile();
    file->setAttribute("format", 4);
    const std::vector<std::pair<const char*, int>> master{{"distortion", 1}, {"masterDrive", 55}, {"compressor", 1}, {"threshold", -27}, {"ratio", 65}, {"attack", 35}, {"release", 260}, {"makeup", 4}};
    for (const auto& [key, value] : master) file->setAttribute(key, value);
    const std::vector<std::pair<const char*, int>> voice{{"filter", 0}, {"cutoff", 1000}, {"resonance", 0}, {"envAmount", 0}, {"envDecay", 200}, {"drive", 0}, {"decay", 2000}, {"level", 0}, {"lfo", 0}, {"lfoRate", 400}, {"lfoDepth", 50}};
    for (auto* row : file->getChildIterator()) for (const auto& [key, value] : voice) row->setAttribute(key, value);
    file->getChildElement(6)->setAttribute("cutoff", 4321);
    file->getChildElement(6)->setAttribute("filter", 3);

    Plugin first;
    first.load(hostState(*file));
    const auto loud = first.play(dry.size());
    check(loud != dry, "the master effects are not heard in the plug-in");
    const auto saved = first.save();
    check(patternIn(saved)->isEquivalentTo(file.get(), true), "the host's saved state is not the pattern that was loaded");

    Plugin second;
    check(!patternIn(second.save())->isEquivalentTo(file.get(), true), "test setup: a new plug-in already has the pattern");
    second.load(saved);
    check(patternIn(second.save())->isEquivalentTo(file.get(), true), "the reopened state differs");
    check(second.play(dry.size()) == loud, "the reopened plug-in plays differently");

    second.load(hostState(*kitFile())); // format 2, so bypassed
    check(second.play(dry.size()) == dry, "with both effects bypassed again the plug-in is not the dry reference");
}

struct Ear final : juce::AudioProcessorListener {
    int dirty = 0;
    void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override {}
    void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails& d) override { if (d.nonParameterStateChanged) ++dirty; }
};

void pump(int ms) {
    const auto until = juce::Time::getMillisecondCounter() + static_cast<juce::uint32>(ms);
    while (juce::Time::getMillisecondCounter() < until) {
        MSG message;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&message); DispatchMessageW(&message); }
        Sleep(5);
    }
}

// The window opens in the host (off screen), twice, a click on a step reaches the kit, and the host hears of it.
void opensItsWindow() {
    Plugin p;
    Ear ear;
    p.instance->addListener(&ear);
    const auto before = patternIn(p.save());
    for (int time = 0; time < 2; ++time) {
        std::unique_ptr<juce::AudioProcessorEditor> editor(p.instance->createEditorAndMakeActive());
        check(editor != nullptr, "the plug-in gives no editor");
        editor->setTopLeftPosition(-5000, -5000);
        editor->addToDesktop(0);
        editor->setVisible(true);
        pump(400);
        check(editor->getWidth() == 1000 && editor->getHeight() == 750, "the window is " + std::to_string(editor->getWidth()) + " by " + std::to_string(editor->getHeight()));
        check(time == 1 || ear.dirty == 0, "opening the window marks the project as changed");
        if (time == 0) {
            HWND inner = static_cast<HWND>(editor->getPeer()->getNativeHandle());
            while (HWND child = GetWindow(inner, GW_CHILD)) inner = child; // the plug-in's own window
            RECT size{};
            GetClientRect(inner, &size);
            // Bell, step 16: empty in the starter pattern. Positions from the 1000 by 750 layout.
            const LPARAM at = MAKELPARAM(970 * size.right / 1000, 413 * size.bottom / 750);
            SendMessageW(inner, WM_MOUSEMOVE, 0, at);
            SendMessageW(inner, WM_LBUTTONDOWN, MK_LBUTTON, at);
            SendMessageW(inner, WM_LBUTTONUP, 0, at);
            pump(300);
            const auto steps = patternIn(p.save())->getChildElement(7)->getStringAttribute("steps");
            std::cout << "  Bell after a click on step 16: " << steps << ", told the host " << ear.dirty << " time(s)\n";
            check(steps.endsWithChar('x') && !patternIn(p.save())->isEquivalentTo(before.get(), true), "a click in the window does not reach the kit");
            check(ear.dirty == 1, "the host is not told once that its project changed");
        }
    }
    p.instance->removeListener(&ear);
}

const ei::perc::test::Case cases[] = {
    {"describes_itself", describesItself},
    {"follows_the_host", followsTheHost},
    {"notes_on_the_first_sample", notesOnTheFirstSample},
    {"saves_and_reopens", savesAndReopens},
    {"opens_its_window", opensItsWindow},
};
}

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;
    return ei::perc::test::runCases(cases, argc, argv);
}
