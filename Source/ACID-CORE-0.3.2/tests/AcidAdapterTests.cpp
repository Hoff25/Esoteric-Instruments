// SPDX-License-Identifier: AGPL-3.0-only
#include <juce_audio_utils/juce_audio_utils.h>
#include "AcidVoice.h"
#include "../app/PatternPanel.h"
#include "host-sync/Cases.h"
#include <algorithm>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {
using Processor = juce::AudioProcessor;
// In-process test hosts must relinquish JUCE's active editor before deleting it.
struct CloseEditor {
    void operator()(juce::AudioProcessorEditor* e) const {
        e->processor.editorBeingDeleted(e);
        delete e;
    }
};
using EditorPtr = std::unique_ptr<juce::AudioProcessorEditor,CloseEditor>;
using Midi = juce::MidiMessage;
void check(bool valid, const char* message) {
    if (!valid) throw std::runtime_error(message);
}
auto processor(int channels) {
    std::unique_ptr<Processor> p(createPluginFilter());
    auto layout = p->getBusesLayout();
    layout.outputBuses.getReference(0) = juce::AudioChannelSet::canonicalChannelSet(channels);
    check(p->setBusesLayout(layout), "Output layout rejected");
    p->setRateAndBufferSizeDetails(48000, 256);
    p->prepareToPlay(48000, 256);
    return p;
}
juce::RangedAudioParameter& parameter(Processor& p, const char* id) {
    for (auto* item : p.getParameters()) {
        auto* r = dynamic_cast<juce::RangedAudioParameter*>(item);
        if (r && r->paramID == id) return *r;
    }
    throw std::runtime_error(id);
}
void set(Processor& p, const char* id, float value) {
    auto& r = parameter(p,id);
    r.setValueNotifyingHost(r.convertTo0to1(value));
}
using Event = std::pair<int, Midi>;
void process(Processor& p, juce::AudioBuffer<float>& audio, std::initializer_list<Event> events) {
    juce::MidiBuffer midi;
    for (const auto& event : events) midi.addEvent(event.second,event.first);
    p.processBlock(audio,midi);
    check(midi.isEmpty(),"MIDI forwarded");
}
std::vector<float> render(Processor& p, int length, std::initializer_list<Event> events = {}) {
    const int channels = p.getTotalNumOutputChannels();
    juce::AudioBuffer<float> audio(channels,length);
    process(p,audio,events);
    if (!length) return {};
    const float* left = audio.getReadPointer(0);
    if (channels == 2) check(std::equal(left,left+length,audio.getReadPointer(1)), "Stereo mismatch");
    return {left,left+length};
}
bool silent(const std::vector<float>& audio) {
    return std::all_of(audio.begin(),audio.end(),[](float s){ return s == 0; });
}
Midi on(int note, int value=127, int channel=1) {
    return Midi::noteOn(channel,note,static_cast<juce::uint8>(value));
}
Midi off(int note) { return Midi::noteOff(1,note); }

void zeroChannelNoteOff() {
    auto p = processor(2);
    set(*p,"source",1);
    render(*p,256);
    check(!silent(render(*p,256,{{0,on(36)}})), "C6 setup: note 36 did not sound");

    juce::AudioBuffer<float> noOutput(0,256);
    process(*p,noOutput,{{0,off(36)}});
    // Claude's C6 v2 allows 2048 samples for the 1200-sample release at 48 kHz.
    for (int block = 0; block < 8; ++block) render(*p,256);
    for (int block = 0; block < 20; ++block)
        check(silent(render(*p,256)), "FAIL C6: note 36 still sounds after the release tail");
    std::cout << "PASS C6: zero-channel note-off followed by 20 silent stereo blocks\n";
}

void zeroChannelTiming() {
    auto p = processor(2);
    auto reference = processor(2);
    for (auto* instrument : {p.get(),reference.get()}) set(*instrument,"source",1);

    constexpr int length = 1025;
    juce::AudioBuffer<float> noOutput(0,length);
    process(*p,noOutput,{{-1,on(36)},{513,on(48)},{513,off(48)},{length,off(36)}});
    render(*reference,length,{{0,on(36)},{513,on(48)},{513,off(48)},{length-1,off(36)}});

    const auto tail = render(*reference,1200);
    check(!silent(tail), "Expected an audible reference release tail");
    check(render(*p,1200)==tail, "Zero-channel callback changed resumed audio timing or MIDI order");
    check(silent(render(*p,256)), "Zero-channel boundary note-off left a held note");
    std::cout << "PASS zero-channel timing: resumed release matches stereo sample for sample\n";
}

void callbackEdges() {
    for (int length : {0, 64}) {
        auto p = processor(2);
        auto reference = processor(2);
        for (auto* instrument : {p.get(),reference.get()}) {
            set(*instrument,"source",1);
            check(!silent(render(*instrument,512,{{0,on(36)}})), "Expected a held note");
        }
        const auto actual = render(*p,length,{{length,off(36)}});
        if (length > 0) {
            check(actual == render(*reference,length,{{length-1,off(36)}}), "Boundary release sample");
            check(render(*p,1200)==render(*reference,1200),"Boundary release tail");
        } else {
            check(render(*p,1200)==render(*reference,1200,{{0,off(36)}}),"Empty callback release tail");
        }
        check(silent(render(*p,64)), "Note stuck after boundary or empty callback");
    }

    auto p = processor(2);
    set(*p,"source",1);
    set(*p,"cutoffHz",8000);
    set(*p,"level",0.5f);
    render(*p,512);
    const auto settled = render(*p,480,{{0,on(36)}});
    check(!silent(settled),"Re-prepare reference silent");
    p->prepareToPlay(48000,64);
    check(render(*p,480,{{0,on(36)}})==settled,"Re-prepare changed the first note");
}

void resonanceAutomation() {
    auto p = processor(2);
    set(*p,"source",1);
    ei::acid::Voice v;
    v.prepare(48000);
    ei::acid::Controls controls;
    std::vector<float> expected(12000);
    auto& param = parameter(*p,"resonanceQ");
    check(param.convertFrom0to1(0)==0.707f && param.convertFrom0to1(1)==3.f,
          "Host resonance range");
    check(std::abs(param.convertFrom0to1(param.getDefaultValue())-0.9f)<1.e-6f,
          "Host resonance default");
    for (const float q : {0.707f,1.5f,3.f,2.f}) {
        set(*p,"resonanceQ",q);
        controls.resonanceQ = q;
        v.setControls(controls);
        if (q==0.707f) v.noteOn(36);
        v.render(expected.data(),expected.size());
        const auto actual = q==0.707f ? render(*p,12000,{{0,on(36)}}) : render(*p,12000);
        for (size_t i=0; i<actual.size(); ++i)
            check(std::abs(actual[i]-expected[i])<0.00001f,"Host Q update missed the held voice");
    }
}

void resonancePresetRecall() {
    auto p = processor(2);
    auto& q = parameter(*p,"resonanceQ");
    auto& decay = parameter(*p,"decayMs");
    set(*p,"decayMs",370);
    juce::MemoryBlock state;
    p->getStateInformation(state);
    auto xml = Processor::getXmlFromBinary(state.getData(),static_cast<int>(state.getSize()));
    check(xml!=nullptr,"Missing state XML");
    auto* entry = xml->getChildByAttribute("id","resonanceQ");
    check(entry!=nullptr,"Missing saved resonance");
    for (const float saved : {2.2f,3.f,6.f,10.f,11.f}) {
        entry->setAttribute("value",saved);
        Processor::copyXmlToBinary(*xml,state);
        set(*p,"resonanceQ",1);
        set(*p,"decayMs",90);
        p->setStateInformation(state.getData(),static_cast<int>(state.getSize()));
        const float expected = saved>10 ? 1.f : std::min(saved,3.f);
        check(std::abs(q.convertFrom0to1(q.getValue())-expected)<1.e-5f,"Saved Q recall");
        check(std::abs(decay.convertFrom0to1(decay.getValue())-(saved>10 ? 90.f : 370.f))<0.01f,
              "Saved companion parameter recall");
    }
}

void midiContract(int channels) {
    auto p = processor(channels);
    check(silent(render(*p,256,{{0,on(36)}})),"MIDI leaked into audition source");
    set(*p,"source",1);
    juce::MidiBuffer stream;
    auto at = [&](int time, const Midi& m){ stream.addEvent(m,time); };
    at(0,on(52,127,2)); at(19,on(36,80)); at(100,on(39)); at(140,off(36));
    at(200,on(41,40)); at(300,on(41,100)); at(400,on(41,0));
    at(444,off(39)); at(444,on(48)); at(600,Midi::controllerEvent(1,123,0));
    std::vector<float> expected(2000);
    ei::acid::Voice v;
    v.prepare(48000);
    int start = 0;
    auto until = [&](int end) { v.render(expected.data()+start,static_cast<size_t>(end-start)); start=end; };
    until(19); v.noteOn(36,80.f/127);
    until(100); v.noteOn(39,1,true);
    until(200); v.noteOn(41,40.f/127,true);
    until(300); v.noteOn(41,100.f/127);
    until(400); v.noteOn(39,1,true);
    until(444); v.noteOff(39); v.noteOn(48);
    until(600); v.release(); until(2000);
    std::vector<float> actual;
    for (int count : {0,19,32,1,1450,498}) {
        const auto cursor = static_cast<int>(actual.size());
        juce::MidiBuffer slice;
        slice.addEvents(stream,cursor,count,-cursor);
        juce::AudioBuffer<float> audio(channels,count);
        p->processBlock(audio,slice);
        check(slice.isEmpty(),"MIDI output");
        if (count == 0) continue;
        const auto* samples = audio.getReadPointer(0);
        actual.insert(actual.end(),samples,samples+count);
        if (channels == 2) check(std::equal(samples,samples+count,audio.getReadPointer(1)),"Stereo mismatch");
    }
    // JUCE maps physical defaults through normalized float parameter ranges.
    for (size_t i = 0; i < expected.size(); ++i) {
        if (std::abs(actual[i] - expected[i]) > 2.e-6f || !std::isfinite(actual[i])) {
            std::cerr << "sample " << i << " actual " << actual[i] << " expected " << expected[i] << '\n';
            throw std::runtime_error("MIDI event order, priority or offset mismatch");
        }
    }
    check(!silent(actual) && actual.back()==0,"Expected a note and release");
}
struct Head final : juce::AudioPlayHead {
    bool playing = false;
    juce::Optional<PositionInfo> getPosition() const override {
        PositionInfo info; info.setIsPlaying(playing); return info;
    }
};
void stateAndTransport() {
    Head head;
    auto p = processor(2);
    p->setPlayHead(&head);
    set(*p,"source",1);
    check(!silent(render(*p,256,{{8,on(36)}})), "Live MIDI while stopped");
    head.playing = true; render(*p,256);
    head.playing = false; render(*p,1200);
    check(silent(render(*p,64)), "Host stop left a voice active");
    set(*p,"cutoffHz",760);
    juce::MemoryBlock state;
    p->getStateInformation(state);
    const auto cutoff = parameter(*p,"cutoffHz").getValue();
    set(*p,"cutoffHz",430);
    check(!silent(render(*p,256,{{0,on(48)}})), "Missing live note");
    p->setStateInformation(state.getData(),static_cast<int>(state.getSize()));
    check(std::abs(parameter(*p,"cutoffHz").getValue()-cutoff)<1.e-6f,"State restore settings");
    render(*p,1200);
    check(silent(render(*p,64)), "Restore retained note");
    render(*p,256,{{0,on(36)}});
    const char invalid[] = "broken";
    p->setStateInformation(invalid,sizeof(invalid));
    check(!silent(render(*p,1600)) && parameter(*p,"cutoffHz").getValue()==cutoff,
          "Invalid state changed processor");
    set(*p,"channel",2);
    render(*p,1200);
    check(silent(render(*p,64,{{0,on(36)}})),"Channel switch retained note");
    check(!silent(render(*p,256,{{0,on(40,127,2)}})), "New MIDI channel ignored");
    set(*p,"source",0); render(*p,1200);
    check(silent(render(*p,64)), "Input switch retained note");
    p->setPlayHead(nullptr);
}
juce::TextButton& auditionKey(juce::AudioProcessorEditor& editor) {
    for (auto* child : editor.getChildren()) {
        auto* key = dynamic_cast<juce::TextButton*>(child);
        if (key && key->getButtonText() == "Hold C2") return *key;
    }
    throw std::runtime_error("Missing Hold C2 audition key");
}

void audition() {
    auto p = processor(2);
    render(*p,64);
    EditorPtr editor(p->createEditorAndMakeActive());
    auto& key = auditionKey(*editor);
    check(key.isEnabled(), "Audition key unavailable");
    key.setState(juce::Button::buttonDown);
    check(!silent(render(*p,256)), "Audition press");
    key.setState(juce::Button::buttonNormal);
    render(*p,1200);
    check(silent(render(*p,64)), "Audition release");
    key.setState(juce::Button::buttonDown);
    render(*p,256);
    editor.reset(); render(*p,1200);
    check(silent(render(*p,64)), "Editor close retained note");
}
template<class T>
T& control(juce::Component& parent, const juce::String& id) {
    auto* found = dynamic_cast<T*>(parent.findChildWithID(id));
    if (!found) throw std::runtime_error("Missing control: " + id.toStdString());
    return *found;
}

void standalonePatternTests(const juce::File* example = nullptr) {
    Processor::setTypeOfNextNewPlugin(Processor::wrapperType_Standalone);
    auto p = processor(2);
    Processor::setTypeOfNextNewPlugin(Processor::wrapperType_Undefined);
    EditorPtr editor(p->createEditorAndMakeActive());
    auto& panel = control<ei::app::PatternPanel>(*editor,"pattern");
    auto button = [&](const juce::String& id) { control<juce::TextButton>(panel,id).onClick(); };
    auto& pitch = control<juce::ComboBox>(panel,"pitch");
    auto& slide = control<juce::ToggleButton>(panel,"slide");
    auto enter = [&](int step, int note, bool glide = false) {
        button("step"+juce::String(step));
        pitch.setSelectedId(note,juce::sendNotificationSync);
        slide.setToggleState(glide,juce::sendNotificationSync);
    };
    button("play");
    check(silent(render(*p,96001)), "New pattern should contain sixteen rests");
    render(*p,54000); // Playhead on step 10. Step 4 has already passed.
    button("step4");
    pitch.setSelectedId(48,juce::sendNotificationAsync);
    panel.refresh(); // The editor timer can run before the queued pitch notification.
    check(pitch.getSelectedId()==48, "Timer refresh erased pending pitch on passed step 4");
    button("step14");
    pitch.setSelectedId(41,juce::sendNotificationAsync);
    button("step5"); // select another step before the pitch notification
    juce::MemoryBlock edited;
    p->getStateInformation(edited);
    auto edits = Processor::getXmlFromBinary(edited.getData(),static_cast<int>(edited.getSize()));
    auto* patternEdits = edits->getChildByName("PATTERN");
    check(patternEdits->getChildElement(3)->getIntAttribute("note")==48
          && patternEdits->getChildElement(13)->getIntAttribute("note")==41
          && patternEdits->getChildElement(4)->getIntAttribute("gate")==0, "Edit saved on wrong step");
    render(*p,23999);
    check(!silent(render(*p,256)), "Upcoming step 14 missed edit");
    render(*p,35744);
    check(!silent(render(*p,256)), "Passed step 4 missed edit on next lap");
    enter(14,1);
    button("stop");
    render(*p,1);
    enter(1,36,true); enter(2,48); enter(4,41,true); enter(6,36);
    enter(8,39); enter(9,36,true); enter(10,36); enter(12,34);
    enter(13,36); enter(15,41); enter(16,31,true);
    juce::MemoryBlock preset;
    p->getStateInformation(preset);

    // Independent event schedule in absolute samples. A bar is 96000 samples at 120 BPM.
    ei::acid::Voice v;
    auto physical = [&](const char* id) {
        auto& param = parameter(*p,id);
        return param.convertFrom0to1(param.getValue());
    };
    v.prepare(48000,{physical("cutoffHz"),physical("resonanceQ"),physical("envOct"),
                     physical("decayMs"),physical("level")});
    std::vector<float> expected(108000);
    int cursor = 0;
    auto until = [&](int end) { v.render(expected.data()+cursor,end-cursor); cursor=end; };
    v.noteOn(36); until(6000); v.noteOn(48,1,true); until(9000); v.release();
    until(18000); v.noteOn(41); until(24000); v.release(); // slide into rest
    until(30000); v.noteOn(36); until(33000); v.release();
    until(42000); v.noteOn(39); until(45000); v.release();
    until(48000); v.noteOn(36); until(54000); v.noteOn(36,1,true); until(57000); v.release();
    until(66000); v.noteOn(34); until(69000); v.release();
    until(72000); v.noteOn(36); until(75000); v.release();
    until(84000); v.noteOn(41); until(87000); v.release();
    until(90000); v.noteOn(31); until(96000); v.noteOn(36,1,true);
    until(102000); v.noteOn(48,1,true); until(105000); v.release(); until(108000);

    auto compare = [&](int block) {
        p->prepareToPlay(48000,block);
        button("play");
        render(*p,0);
        for (int start = 0; start < static_cast<int>(expected.size()); start += block) {
            const auto part = render(*p,std::min(block,static_cast<int>(expected.size())-start));
            check(std::equal(part.begin(),part.end(),expected.begin()+start),
                  "Pattern audio disagrees with independent voice schedule");
        }
    };
    compare(257);
    button("stop"); button("play");
    check(!silent(render(*p,500)), "Device restart fixture expected a held slide");
    p->prepareToPlay(48000,256);
    check(silent(render(*p,96001)), "Device restart resumed pattern transport");
    enter(1,70);
    p->setStateInformation(preset.getData(),static_cast<int>(preset.getSize()));
    check(silent(render(*p,256)), "Restored session resumed playback");
    compare(6001);
    button("stop"); button("play"); // both commands between audio callbacks
    check(!silent(render(*p,64)), "Fast stop/play missed the first step");
    auto corrupt = Processor::getXmlFromBinary(preset.getData(),static_cast<int>(preset.getSize()));
    corrupt->getChildByName("PATTERN")->getChildElement(0)->setAttribute("note","36oops");
    juce::MemoryBlock badState;
    Processor::copyXmlToBinary(*corrupt,badState);
    p->setStateInformation(badState.getData(),static_cast<int>(badState.getSize()));
    render(*p,1200);
    check(!silent(render(*p,256)), "Invalid pattern interrupted playback");
    p->setStateInformation(preset.getData(),static_cast<int>(preset.getSize()));
    render(*p,1200);
    check(silent(render(*p,6200)), "Restoring a held pattern left pending notes");
    button("play");
    check(!silent(render(*p,256)), "Restored pattern did not play");
    set(*p,"source",1); render(*p,1200);
    check(silent(render(*p,64)), "Switching to MIDI retained a pattern note");
    set(*p,"source",0);
    check(silent(render(*p,7000)), "Returning to the panel restarted playback");

    // Start from a saved 0.1.2 state and enter one detached note at a different tempo.
    auto legacy = Processor::getXmlFromBinary(preset.getData(),static_cast<int>(preset.getSize()));
    legacy->deleteAllChildElementsWithTagName("PATTERN");
    juce::MemoryBlock oldState;
    Processor::copyXmlToBinary(*legacy,oldState);
    p->setStateInformation(oldState.getData(),static_cast<int>(oldState.getSize()));
    button("play");
    check(silent(render(*p,96001)), "Legacy state brought back pattern notes");
    button("stop");
    control<juce::Slider>(panel,"bpm").setValue(150,juce::sendNotificationSync);
    enter(1,36);
    button("play");
    check(!silent(render(*p,200)), "Pattern note did not start");
    enter(1,1); // editing the sounding step to a rest does not truncate its gate
    render(*p,2000);
    check(!silent(render(*p,200)), "Editing the playing step truncated its gate");
    juce::AudioBuffer<float> noOutput(0,1200);
    process(*p,noOutput,{});
    check(silent(render(*p,1199)), "Gate was late at 150 BPM in a zero-channel callback");
    enter(1,48);
    button("reset");
    check(silent(render(*p,1)), "Reset started a step before the boundary");
    check(!silent(render(*p,256)), "Reset failed to restart step 1 on the boundary");
    button("stop"); render(*p,1200);
    check(silent(render(*p,96000)), "Stop left a note or pending pattern event");
    if (example) {
        check(example->replaceWithData(preset.getData(),preset.getSize()), "Example preset write failed");
        juce::MemoryBlock fromDisk;
        check(example->loadFileAsData(fromDisk) && fromDisk == preset, "Example preset readback failed");
        p->setStateInformation(fromDisk.getData(),static_cast<int>(fromDisk.getSize()));
        p->prepareToPlay(48000,256);
        button("step1");
        button("play");
        const auto waveFile = example->withFileExtension("wav");
        check(!waveFile.existsAsFile(), "Preview WAV already exists");
        std::unique_ptr<juce::OutputStream> stream = waveFile.createOutputStream();
        auto writer = juce::WavAudioFormat().createWriterFor(stream,
            juce::AudioFormatWriterOptions{}.withSampleRate(48000).withNumChannels(1).withBitsPerSample(16));
        check(writer != nullptr, "Example WAV open failed");
        for (int i = 0; i < 192000; i += 256) {
            const auto part = render(*p,256);
            const auto* samples = part.data();
            check(writer->writeFromFloatArrays(&samples,1,256), "Example WAV write failed");
        }
        button("stop");
        const auto tail = render(*p,1200);
        const auto* samples = tail.data();
        check(writer->writeFromFloatArrays(&samples,1,1200), "Example release write failed");
        const auto image = editor->createComponentSnapshot(editor->getLocalBounds());
        auto png = example->withFileExtension("png").createOutputStream();
        check(png != nullptr && juce::PNGImageFormat().writeImageToStream(image,*png), "Editor preview failed");
    }
    std::cout << "PASS standalone editor, 16-step wrap, detached notes, rests, same/different-pitch slides, "
                 "tempo, reset, stop, MIDI switch and preset recall\n";
}

struct PatternHead final : juce::AudioPlayHead {
    juce::Optional<PositionInfo> position;
    juce::Optional<PositionInfo> getPosition() const override { return position; }
};

auto vstPattern(int rate, int slideMask) {
    Processor::setTypeOfNextNewPlugin(Processor::wrapperType_VST3);
    auto p = processor(2);
    Processor::setTypeOfNextNewPlugin(Processor::wrapperType_Undefined);
    juce::MemoryBlock state;
    p->getStateInformation(state);
    auto xml = Processor::getXmlFromBinary(state.getData(), static_cast<int>(state.getSize()));
    xml->deleteAllChildElementsWithTagName("PATTERN");
    ei::acid::Pattern pattern;
    for (int i = 0; i < 16; ++i)
        pattern.steps[i] = {36 + i, true, (slideMask & (1 << i)) != 0};
    xml->addChildElement(ei::app::StandalonePattern::encode(pattern).createXml().release());
    Processor::copyXmlToBinary(*xml, state);
    p->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    p->setRateAndBufferSizeDetails(rate, 512);
    p->prepareToPlay(rate, 512);
    return p;
}

ei::acid::Voice referenceVoice(Processor& p, int rate) {
    auto value = [&](const char* id) {
        auto& param = parameter(p,id);
        return param.convertFrom0to1(param.getValue());
    };
    ei::acid::Voice voice;
    voice.prepare(rate,{value("cutoffHz"), value("resonanceQ"), value("envOct"), value("decayMs"), value("level")});
    return voice;
}

#include "PerformanceTests.h"
#include "PanelEdges.h"
#include "ChoiceTests.h"

void hostTransportCases() {
    using namespace ei::fixture;
    auto traces = cases();
    // Claude's H5. At 120 BPM and 48 kHz, gates end 3000 samples after each step.
    traces.push_back({"H5_large_project_position", "Start on step 2 beyond 32-bit sample time",
                      48000, 0, 512, true, {{5'000'000'000LL, 40000.5, 120, true, 13000}},
                      {{0, Kind::on, 2, false}, {3000, Kind::off, 2, false},
                       {6000, Kind::on, 3, false}, {9000, Kind::off, 3, false},
                       {12000, Kind::on, 4, false}}});
    int failures = 0;
    for (const auto& test : traces) {
        std::vector<std::vector<std::uint32_t>> partitions{{test.block}};
        if (test.anyBlockSize) partitions.push_back({0, 1, 257, 64, 4096, 192});
        for (const auto& sizes : partitions) {
            PatternHead head;
            auto p = vstPattern(test.rate, test.slideSteps);
            p->setPlayHead(&head);
            auto oracle = referenceVoice(*p, test.rate);
            std::vector<float> expected;
            for (const auto& segment : test.segments) expected.resize(expected.size() + segment.length);
            std::size_t cursor = 0;
            auto until = [&](std::size_t end) {
                oracle.render(expected.data() + cursor, end - cursor);
                cursor = end;
            };
            for (const auto& event : test.expected) {
                until(static_cast<std::size_t>(event.sample));
                if (event.kind == Kind::on) oracle.noteOn(36 + event.step, 1, event.legato);
                else oracle.release();
            }
            until(expected.size());
            cursor = 0;
            for (const auto& cb : callbacks(test, sizes)) {
                juce::AudioPlayHead::PositionInfo pos;
                pos.setIsPlaying(cb.playing);
                pos.setTimeInSamples(cb.hostSample);
                pos.setPpqPosition(cb.ppq);
                pos.setBpm(cb.bpm);
                head.position = pos;
                const auto actual = render(*p, static_cast<int>(cb.length));
                const auto difference = std::mismatch(actual.begin(), actual.end(), expected.begin() + cursor);
                if (difference.first != actual.end()) {
                    std::cerr << "FAIL " << test.name << " at rendered sample "
                              << cursor + (difference.first - actual.begin()) << "\n";
                    ++failures;
                    break;
                }
                cursor += cb.length;
            }
            if (cursor == expected.size()) std::cout << "PASS " << test.name << " (" << sizes.size()
                                                    << " callback sizes, " << cursor << " samples)\n";
        }
    }
    check(failures == 0, "VST3 processor audio disagrees with host transport traces");
}

void heldAuditionAcrossHostTransport() {
    PatternHead head;
    auto p = vstPattern(48000, 0);
    p->setPlayHead(&head);
    EditorPtr editor(p->createEditorAndMakeActive());
    auto& key = auditionKey(*editor);

    // Claude's H7. Start at PPQ 0.1, between steps. C2 releases immediately.
    // The next pattern note (C#2) starts at PPQ 0.25, 3600 samples after Play.
    constexpr int block = 512, playAt = 2048, stopAt = 10240, end = 12288;
    std::vector<float> expected(end);
    auto voice = referenceVoice(*p, 48000);
    int cursor = 0;
    auto until = [&](int sample) {
        voice.render(expected.data() + cursor, static_cast<std::size_t>(sample - cursor));
        cursor = sample;
    };
    until(block); voice.noteOn(36);
    until(playAt); voice.release();
    until(playAt + 3600); voice.noteOn(37);
    until(playAt + 6600); voice.release();
    until(end);

    juce::AudioPlayHead::PositionInfo pos;
    pos.setBpm(120);
    for (int stream = 0; stream < end; stream += block) {
        const bool playing = stream >= playAt && stream < stopAt;
        const int offset = std::clamp(stream - playAt, 0, stopAt - playAt);
        pos.setIsPlaying(playing);
        pos.setPpqPosition(0.1 + offset / 24000.0);
        pos.setTimeInSamples(2400 + offset);
        head.position = pos;
        if (stream == block) {
            check(key.isEnabled(), "H7: audition key unavailable while stopped");
            key.setState(juce::Button::buttonDown);
        }
        const auto actual = render(*p, block);
        const auto mismatch = std::mismatch(actual.begin(), actual.end(), expected.begin() + stream);
        if (mismatch.first != actual.end()) {
            const char* phase = stream < playAt ? "audition" : playing ? "playback" : "after stop";
            throw std::runtime_error(std::string("H7 output mismatch during ") + phase + " at sample "
                                     + std::to_string(stream + (mismatch.first - actual.begin())));
        }
    }
    key.setState(juce::Button::buttonNormal);
    std::cout << "PASS H7: held C2 released at Play and stayed released after Stop (12288 samples)\n";
}

void hostEditorAndFallbacks() {
    using Position = juce::AudioPlayHead::PositionInfo;
    PatternHead head;
    auto p = vstPattern(48000, 0);
    p->setPlayHead(&head);
    EditorPtr editor(p->createEditorAndMakeActive());
    auto& panel = control<juce::Component>(*editor,"pattern");
    check(panel.findChildWithID("play") == nullptr, "VST3 must follow host transport");
    control<juce::TextButton>(panel,"step1").onClick();
    control<juce::ComboBox>(panel,"pitch").setSelectedId(55,juce::sendNotificationSync);
    control<juce::Slider>(panel,"bpm").setValue(150,juce::sendNotificationSync);
    juce::MemoryBlock saved;
    p->getStateInformation(saved);
    control<juce::ComboBox>(panel,"pitch").setSelectedId(24,juce::sendNotificationSync);
    p->setStateInformation(saved.getData(),static_cast<int>(saved.getSize()));
    check(silent(render(*p,400)), "Absent playhead position started the VST pattern");
    auto oracle = referenceVoice(*p, 48000);
    auto compare = [&](int length, const char* message) {
        std::vector<float> expected(length);
        oracle.render(expected.data(), expected.size());
        check(render(*p,length) == expected, message);
    };
    auto status = [&] {
        control<juce::TextButton>(panel,"step1").onClick(); // refresh editor status
        return control<juce::Label>(panel,"status").getText();
    };
    Position pos;
    pos.setIsPlaying(true);
    pos.setBpm(std::numeric_limits<double>::quiet_NaN());
    pos.setTimeInSamples(1000);
    head.position = pos;
    oracle.noteOn(55); compare(2400, "Restored VST pitch or local-phase fallback wrong");
    pos.setTimeInSamples(3400); head.position = pos;
    oracle.release(); compare(2400, "Fallback BPM gate must use saved tempo (150)");
    pos.setTimeInSamples(5800); head.position = pos;
    oracle.noteOn(37); compare(100, "Local phase restarted at a callback");
    check(status().contains("Local phase") && status().contains("Fallback BPM"), "Fallback status missing");
    pos.setTimeInSamples(5902); head.position = pos;
    oracle.release(); oracle.noteOn(55);
    compare(100, "Sample-only seek did not restart the local pattern");
    pos.setPpqPosition(1.0); pos.setPpqPositionOfLastBarStart(1.0);
    pos.setTimeSignature(juce::AudioPlayHead::TimeSignature{4,4});
    pos.setBpm(400); pos.setTimeInSamples(1000);
    head.position = pos;
    oracle.release(); oracle.noteOn(55); compare(900, "4/4 anchor or host BPM above 300 failed");
    pos.setPpqPosition(1.125); pos.setTimeInSamples(1900); head.position = pos;
    oracle.release(); compare(900, "400 BPM midpoint wrong");
    check(status().contains("4/4 bar") && status().contains("Host BPM"), "Host status missing");
    pos.setTimeSignature(juce::AudioPlayHead::TimeSignature{3,4});
    pos.setPpqPosition(1.25); pos.setTimeInSamples(2800); head.position = pos;
    oracle.noteOn(41); compare(100, "Non-4/4 grid must use PPQ zero");
    check(status().contains("PPQ grid"), "Continuous-grid status missing");
    // With PPQ, a two-sample correction stays within the 1 ms tolerance.
    pos.setPpqPosition(1.25 + 102.0 / 7200); pos.setTimeInSamples(2902); head.position = pos;
    compare(798, "Sample counter interrupted a note within the PPQ tolerance");
    pos.setPpqPosition(1.375); pos.setTimeInSamples(3700); head.position = pos;
    oracle.release(); compare(900, "Midpoint moved after a sub-ms PPQ correction");
    pos.setPpqPosition(1.5); pos.setTimeInSamples(4600); head.position = pos;
    oracle.noteOn(42); compare(100, "Grid did not resume after the tiny seek");
    // At Stop, captured Bitwig callbacks kept their sample timestamp frozen while PPQ advanced.
    pos.setPpqPosition(1.5 + 100.0 / 7200); head.position = pos;
    compare(100, "Frozen sample counter cut the note despite continuous PPQ");
    pos.setBpm(1000); head.position = pos;
    oracle.release(); compare(1500, "Unsupported tempo retained a note");
    check(status().contains("out of range"), "Unsupported tempo status missing");
    std::cout << "PASS VST3 editor and recall, missing transport/PPQ/tempo, 4/4 and global grid, "
                 "400 BPM, sub-ms seek and range status\n";
}

void replayBitwig(const juce::File& capture, bool slideFromStep16) {
    // Independent score for the one-bar, 137 BPM test. Round each absolute
    // boundary up once, then release the downbeat at the first observed wrap.
    juce::StringArray lines;
    capture.readLines(lines);
    PatternHead head;
    auto p = vstPattern(48000, slideFromStep16 ? 1 << 15 : 0);
    p->setPlayHead(&head);
    auto oracle = referenceVoice(*p, 48000);
    int step = 0, stream = 0, releaseAt = -1, wraps = 0;
    bool wasRunning = false, started = false;
    auto boundary = [](int half) { return (half * 360000 + 136) / 137; };
    for (const auto& line : lines) {
        if (line.isEmpty() || !juce::CharacterFunctions::isDigit(line[0])) continue;
        const auto fields = juce::StringArray::fromTokens(line, ",", "");
        check(fields.size() >= 15 && fields[2] == "192" && fields[3] == "48000"
              && fields[10] == "137" && fields[12] == "4" && fields[13] == "8",
              "Unexpected Bitwig capture configuration");
        const bool running = fields[4] == "1";
        const double ppq = fields[9].getDoubleValue();
        if (!started) { check(running && ppq == 4, "Capture must start on bar 2"); started = true; }
        juce::AudioPlayHead::PositionInfo pos;
        pos.setIsPlaying(running);
        pos.setTimeInSamples(fields[8].getLargeIntValue());
        pos.setPpqPosition(ppq);
        pos.setBpm(137);
        head.position = pos;
        if (!running && wasRunning) oracle.release();
        wasRunning = running;
        std::array<float,192> expected;
        for (auto& sample : expected) {
            if (running && stream == boundary(2 * step)) {
                const int index = step % 16;
                const bool glide = slideFromStep16 && step > 0 && index == 0;
                oracle.noteOn(36 + index, 1.0f, glide);
                releaseAt = slideFromStep16 && index == 15 ? -1 : boundary(2 * step + 1);
                if (step > 0 && step % 16 == 0) {
                    const int observed = ((stream + 191) / 192) * 192;
                    if (observed != stream) releaseAt = observed;
                    ++wraps;
                    std::cout << "Wrap " << wraps << ": downbeat gate " << releaseAt - stream << " samples\n";
                }
                ++step;
            }
            if (running && stream == releaseAt) oracle.release();
            oracle.render(&sample, 1);
            ++stream;
        }
        const auto actual = render(*p,192);
        const auto diff = std::mismatch(actual.begin(), actual.end(), expected.begin());
        if (diff.first != actual.end())
            throw std::runtime_error("Bitwig replay mismatch at capture row " + fields[0].toStdString()
                                     + ", sample " + std::to_string(stream - 192 + (diff.first - actual.begin())));
    }
    check(wraps == 9 && !wasRunning && stream == 839232, "Incomplete Bitwig loop capture");
    std::cout << "PASS real Bitwig callback replay " << (slideFromStep16 ? "with step 16 slide" : "with ordinary gates")
              << ", " << wraps << " wraps, " << stream << " samples\n";
}

void benchmark(int block) {
    using Clock = std::chrono::steady_clock;
    auto p = processor(2);
    set(*p,"source",1);
    juce::AudioBuffer<float> audio(2,block);
    juce::MidiBuffer midi;
    midi.ensureSize(128);
    const int blocks = 48000*60/block;
    std::vector<double> us(static_cast<size_t>(blocks));
    auto& cutoff = parameter(*p,"cutoffHz");
    auto& resonance = parameter(*p,"resonanceQ");
    for (int i=0; i<blocks; ++i) {
        cutoff.setValueNotifyingHost(static_cast<float>(i%256)/255);
        resonance.setValueNotifyingHost(static_cast<float>(i%128)/127);
        if (i%32 == 0) midi.addEvent(on(36+(i/32)%24),0);
        const auto begin = Clock::now();
        p->processBlock(audio,midi);
        us[static_cast<size_t>(i)] = std::chrono::duration<double,std::micro>(Clock::now()-begin).count();
    }
    std::sort(us.begin(),us.end());
    const double budget = block*1.e6/48000;
    std::cout << "Offline 60 s / 48 kHz, block=" << block << " deadline_us=" << budget
              << " p99_us=" << us[static_cast<size_t>(blocks*99/100)] << " max_us=" << us.back()
              << " over_deadline=" << (us.end()-std::upper_bound(us.begin(),us.end(),budget)) << '\n';
}
#if JUCE_WINDOWS
// Optional hardware run. Render the real processor, then send silence to the DAC.
class DeviceProbe final : public juce::AudioIODeviceCallback {
public:
    DeviceProbe(Processor& processorToTest, int block)
        : p(processorToTest), size(block), timings(static_cast<size_t>((48000*60+block-1)/block)) {
        midi.ensureSize(128);
    }
    void audioDeviceAboutToStart(juce::AudioIODevice*) override {}
    void audioDeviceStopped() override {}
    void audioDeviceIOCallbackWithContext(const float* const*, int, float* const* outputs,
                                         int channels, int length, const juce::AudioIODeviceCallbackContext&) override {
        if (written < timings.size() && channels == 2 && length == size && outputs[0] && outputs[1]) {
            juce::AudioBuffer<float> buffer(outputs,channels,length);
            if (written%32==0) midi.addEvent(on(36+static_cast<int>(written/32%24)),0);
            const auto start = std::chrono::steady_clock::now();
            p.processBlock(buffer,midi);
            timings[written++] = std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count();
            if (written==timings.size()) done.store(true);
        }
        for (int i=0; i<channels; ++i)
            if (outputs[i]) juce::FloatVectorOperations::clear(outputs[i],length);
    }
    void report() {
        check(done.load(),"Device did not deliver the requested 60 s of callbacks");
        std::sort(timings.begin(),timings.end());
        const auto limit = size*1.e6/48000;
        std::cout << "Hardware callbacks=" << written << " block=" << size
                  << " p99_us=" << timings[timings.size()*99/100] << " max_us=" << timings.back()
                  << " over_deadline=" << timings.end()-std::upper_bound(timings.begin(),timings.end(),limit) << '\n';
    }
    std::atomic<bool> done{false};
private:
    Processor& p;
    int size;
    juce::MidiBuffer midi;
    std::vector<double> timings;
    size_t written = 0;
};
void hardwareProbe() {
    for (auto mode : {juce::WASAPIDeviceMode::sharedLowLatency, juce::WASAPIDeviceMode::shared}) {
        std::unique_ptr<juce::AudioIODeviceType> type(juce::AudioIODeviceType::createAudioIODeviceType_WASAPI(mode));
        if (!type) continue;
        type->scanForDevices();
        const auto names = type->getDeviceNames(false);
        std::cout << type->getTypeName() << " outputs: " << names.joinIntoString(" | ") << std::endl;
        for (const auto& name : names) {
            if (!name.containsIgnoreCase("Focusrite") && !name.containsIgnoreCase("Scarlett")) continue;
            std::unique_ptr<juce::AudioIODevice> device(type->createDevice(name,{}));
            if (!device) continue;
            const auto sizes = device->getAvailableBufferSizes();
            std::cout << name << " reported buffer sizes:";
            for (int size : sizes) std::cout << " " << size;
            std::cout << std::endl;
            for (int block : {64,192}) {
                if (!sizes.contains(block)) continue;
                juce::BigInteger stereo;
                stereo.setRange(0,2,true);
                const auto error = device->open({},stereo,48000,block);
                if (error.isNotEmpty()) { std::cout << "Open " << block << ": " << error << '\n'; continue; }
                if (device->getCurrentBufferSizeSamples()!=block || device->getCurrentSampleRate()!=48000) {
                    std::cout << "Negotiated " << device->getCurrentBufferSizeSamples() << " at " << device->getCurrentSampleRate() << '\n';
                    device->close();
                    continue;
                }
                auto p = processor(2);
                p->setRateAndBufferSizeDetails(48000,block);
                p->prepareToPlay(48000,block);
                set(*p,"source",1);
                DeviceProbe probe(*p,block);
                const auto startXruns = device->getXRunCount();
                device->start(&probe);
                for (int tick=0; !probe.done.load() && tick<3500; ++tick) {
                    parameter(*p,"resonanceQ").setValueNotifyingHost(static_cast<float>(tick%101)/100);
                    set(*p,"cutoffHz",40.0f*std::pow(200.f,(tick%101)/100.0f));
                    juce::Thread::sleep(20);
                }
                device->stop();
                const auto endXruns = device->getXRunCount();
                std::cout << "Driver xrun delta=" << (startXruns>=0 && endXruns>=0 ? endXruns-startXruns : -1)
                          << " (-1 = unavailable)" << std::endl;
                device->close();
                probe.report();
            }
        }
    }
}
#endif
}
int main(int argc, char** argv) {
    try {
        juce::ScopedJuceInitialiser_GUI gui;
        if (argc==2 && juce::String(argv[1])=="--choices") {
            runChoices();
            return 0;
        }
        if (argc==2 && juce::String(argv[1])=="--editor-edges") {
            runEdges();
            return 0;
        }
        if (argc>=2 && juce::String(argv[1])=="--performance") {
            runPerformance(argc==3 ? juce::File(argv[2]) : juce::File{});
            return 0;
        }
        if (argc==3 && juce::String(argv[1])=="--bitwig-capture") {
            const juce::File capture(argv[2]);
            replayBitwig(capture, false);
            replayBitwig(capture, true);
            return 0;
        }
        if (argc==2 && juce::String(argv[1])=="--host-sync") {
            hostTransportCases(); heldAuditionAcrossHostTransport(); hostEditorAndFallbacks(); return 0;
        }
        if (argc>=2 && juce::String(argv[1])=="--pattern") {
            const juce::File output(argc==3 ? juce::String(argv[2]) : juce::String{});
            standalonePatternTests(argc==3 ? &output : nullptr);
            return 0;
        }
#if JUCE_WINDOWS
        if (argc==2 && juce::String(argv[1])=="--scarlett") { hardwareProbe(); return 0; }
#endif
        zeroChannelNoteOff();
        if (argc==2 && juce::String(argv[1])=="--c6") return 0;
        zeroChannelTiming();
        hostTransportCases();
        heldAuditionAcrossHostTransport();
        hostEditorAndFallbacks();
        standalonePatternTests();
        midiContract(1); midiContract(2); callbackEdges(); stateAndTransport(); audition(); resonanceAutomation(); resonancePresetRecall();
        std::cout << "Mono/stereo MIDI, state, host stop and editor audition passed\n";
        benchmark(64); benchmark(192);
        return 0;
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
