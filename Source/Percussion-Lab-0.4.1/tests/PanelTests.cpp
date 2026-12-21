// SPDX-License-Identifier: AGPL-3.0-only
// Windowless integration: use the real controls, callback, XML and host-state entry points.
#include "PercussionEditor.h"
#include "LivePanel.h"
#include "TestMain.h"
#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include "AudioThreadWatch.h"

namespace {
using namespace ei::perc;
using test::check;
using Key = LivePanel::Key;
using Press = PercussionProcessor::ReturnPress;
using Audio = std::vector<float>;
constexpr int tick = 4800, bar = 16 * tick; // 150 BPM, 48 kHz

struct Host final : juce::AudioPlayHead {
    bool playing = false;
    int sample = 0;
    juce::Optional<PositionInfo> getPosition() const override {
        PositionInfo info;
        info.setIsPlaying(playing);
        info.setBpm(150.0);
        info.setPpqPosition(sample / (4.0 * tick));
        info.setTimeInSamples(sample);
        return info;
    }
};

struct Rig {
    Host host;
    std::unique_ptr<PercussionProcessor> owned;
    std::unique_ptr<PercussionEditor> window;

    explicit Rig(bool plugin = false) {
        using AP = juce::AudioProcessor;
        AP::setTypeOfNextNewPlugin(plugin ? AP::wrapperType_VST3 : AP::wrapperType_Standalone);
        owned = std::make_unique<PercussionProcessor>();
        AP::setTypeOfNextNewPlugin(AP::wrapperType_Undefined);
        if (plugin) owned->setPlayHead(&host);
        owned->prepareToPlay(48000.0, 2048);
        const auto xml = juce::parseXML(juce::File(juce::String(PL_TEST_DATA) + "/Full kit 150 - Master switches.perclab"));
        check(xml && owned->loadStateXml(*xml) && owned->getPattern().tempoBpm == 150, "150 BPM fixture");
        reopen();
    }
    void reopen() {
        window.reset();
        window = std::make_unique<PercussionEditor>(*owned);
    }
    LivePanel& panel() { return window->panel(); }
    void key(Key k) { panel().key(k).triggerClick(); }
    void play(bool on) {
        if (owned->followsHost()) host.playing = on;
        else if (owned->isPlayRequested() != on) key(Key::play);
    }
    Audio run(int samples, int block = 509) {
        Audio audio;
        while (samples > 0) {
            const int n = std::min(samples, block);
            juce::AudioBuffer<float> data(2, n);
            juce::MidiBuffer midi;
            const auto used = audiothread::watch([&] { owned->processBlock(data, midi); });
            check(used.names.empty(), "callback used " + used.names);
            const auto* left = data.getReadPointer(0);
            check(std::equal(left, left + n, data.getReadPointer(1)), "stereo mismatch");
            audio.insert(audio.end(), left, left + n);
            samples -= n;
            if (host.playing) host.sample += n;
        }
        return audio;
    }
    void load(const juce::XmlElement& xml, bool byHost, bool valid) {
        if (byHost) {
            juce::MemoryBlock state;
            juce::AudioProcessor::copyXmlToBinary(xml, state);
            owned->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
        } else {
            check(owned->loadStateXml(xml) == valid, "unexpected XML result");
        }
    }
};

void snapshot(PercussionEditor& editor) {
    const auto path = juce::SystemStats::getEnvironmentVariable("PL_SNAPSHOT", {});
    if (path.isEmpty()) return;
    const auto image = editor.createComponentSnapshot(editor.getLocalBounds());
    const juce::File file(path);
    check(image.isValid() && !file.exists(), "missing image or existing screenshot");
    juce::FileOutputStream stream(file);
    juce::PNGImageFormat png;
    check(stream.openedOk() && png.writeImageToStream(image, stream), "snapshot not written");
    std::cout << "  offscreen JUCE editor " << path << '\n';
}

void layout() {
    Rig rig;
    auto& face = rig.panel();
    check(face.isVisible() && !rig.window->setupView().isVisible(), "live view at startup");
    for (auto* a : face.getChildren()) {
        check(face.getLocalBounds().contains(a->getBounds()) && !a->getBounds().isEmpty(), "bounds " + a->getTitle().toStdString());
        for (auto* b : face.getChildren())
            check(a == b || !a->getBounds().intersects(b->getBounds()), "overlap " + a->getTitle().toStdString());
    }
    for (int s = 0; s < stepCount; ++s) {
        const auto bounds = face.stepKey(s).getBounds();
        check(!bounds.intersects(face.cueLight(s)) && face.cueLight(s).getCentreX() == bounds.getCentreX(), "playhead");
        if (s > 0) check((bounds.getX() - face.stepKey(s - 1).getRight() > 8) == (s % 4 == 0), "step grouping");
    }
    rig.window->showPanel(false);
    check(!face.isVisible() && rig.window->setupView().isVisible(), "setup view");
    rig.window->showPanel(true);
    check(face.isVisible() && !rig.window->setupView().isVisible(), "live view again");
}

void panelKeys() {
    Rig rig;
    auto& p = *rig.owned;
    auto& face = rig.panel();
    for (int r = 0; r < rowCount; ++r) {
        auto expected = p.getPattern();
        face.rowKey(r).press(false);
        check(face.rowKey(r).isLit() && rig.window->selectedRow() == r && p.getPattern() == expected, "row selection");
        for (int s = 0; s < stepCount; ++s) {
            auto& step = face.stepKey(s);
            step.press(true);
            expected.steps[static_cast<std::size_t>(r)][static_cast<std::size_t>(s)] = Step::rest;
            check(p.getPattern() == expected && !step.isLit() && step.mark() == PanelKey::Mark::none, "right clear");
            step.press(false);
            check(p.getStep(r, s) == Step::hit && step.mark() == PanelKey::Mark::dot, "hit");
            step.press(false);
            check(p.getStep(r, s) == Step::accent && step.mark() == PanelKey::Mark::triangle, "accent");
            step.press(false);
            check(p.getPattern() == expected, "rest");
        }
        const int other = (r + 1) % rowCount;
        face.muteKey().press(false);
        face.rowKey(other).press(false);
        check(p.mutedRows() == rowBit(other) && rig.window->selectedRow() == r && face.rowKey(other).looksMuted() && !face.muteArmed(), "mute changed selection");
        face.rowKey(other).press(true);
        check(!p.mutedRows() && rig.window->selectedRow() == r, "right-click unmute");
    }
}

Audio performance(bool host, bool edited, int omit, bool recall = true) {
    Rig rig(host);
    auto& p = *rig.owned;
    auto& face = rig.panel();
    if (omit >= 0) for (int s = 0; s < stepCount; ++s) p.setStep(omit, s, Step::rest);
    const auto saved = p.getPattern();
    rig.key(Key::mark);
    rig.play(true);
    auto out = rig.run(2 * tick + 43);
    if (edited) {
        face.rowKey(3).press(false);
        face.knob(Control::decay).turnBy(-0.15);
        face.stepKey(9).press(false);
        face.muteKey().press(false);
        face.rowKey(4).press(false);
        auto want = saved;
        const int decay = p.getPattern().shape[3].get(Control::decay);
        check(decay < saved.shape[3].get(Control::decay) && saved.steps[3][9] == Step::hit, "shorten decay");
        want.steps[3][9] = Step::accent;
        want.shape[3].set(Control::decay, decay);
        check(p.getPattern() == want && p.mutedRows() == rowBit(4) && rig.window->selectedRow() == 3, "variation");
    }
    const auto add = [&](int n) {
        const auto more = rig.run(n);
        out.insert(out.end(), more.begin(), more.end());
    };
    add(bar + 9 * tick + 111 - static_cast<int>(out.size()));
    rig.window->refreshFromProcessor();
    if (!host && edited && omit == -1) snapshot(*rig.window);
    if (recall) rig.key(Key::ret);
    check(p.returnPending() == recall && p.displayedStep() == 9, "queue on 10");
    add(2 * bar - static_cast<int>(out.size()));
    check(p.returnsApplied() == 0 && p.returnPending() == recall && p.displayedStep() == 15, "early return");
    add(1);
    check(p.returnsApplied() == (recall ? 1u : 0u) && !p.returnPending() && p.displayedStep() == 0, "missed 01");
    if (recall) check(p.getPattern() == saved && !p.mutedRows(), "kit not restored on 01");
    add(2 * bar - 1);
    return out;
}

void fixture() {
    for (bool host : {false, true}) {
        const auto ref = performance(host, false, -1, false);
        check(performance(host, false, -1) == ref, "unchanged recall altered the downbeat");
        const auto edit = performance(host, true, -1);
        const auto refNoKick = performance(host, false, 0), editNoKick = performance(host, true, 0);
        const auto editNoOpen = performance(host, true, 4);
        double kickError = 0.0;
        int changed = 0, restoredHat = 0;
        for (int i = 0; i < 4 * bar; ++i) {
            const auto k = static_cast<std::size_t>(i);
            kickError = std::max(kickError, std::abs((double(edit[k]) - editNoKick[k]) - (double(ref[k]) - refNoKick[k])));
            if (ref[k] != edit[k]) ++changed;
            if (i < 2 * bar + 6 * tick) check(edit[k] == editNoOpen[k], "open hat audible while muted");
            else {
                if (edit[k] != editNoOpen[k]) ++restoredHat;
                check(edit[k] == ref[k], "different from reference after step 07");
            }
        }
        std::cout << "  " << (host ? "VST3 adapter" : "standalone adapter") << " kick max difference " << kickError
                  << ", changed samples " << changed << ", restored hat samples " << restoredHat << '\n';
        check(kickError < 2.0e-7 && changed > 1000 && restoredHat > 1000, "unchanged kick, variation, open hat recovery");
    }
}

void controls() {
    Rig rig;
    auto& p = *rig.owned;
    auto& face = rig.panel();
    auto expected = p.getPattern();
    face.rowKey(3).press(false);
    for (auto c : {Control::cutoff, Control::resonance, Control::envelopeAmount, Control::decay, Control::drive, Control::level}) {
        face.knob(c).turnBy(-1.0);
        expected.shape[3].set(c, info(c).low);
        check(p.getPattern() == expected && face.knob(c).shownValue() == info(c).low, std::string(info(c).name) + " low");
        face.knob(c).turnBy(1.0);
        expected.shape[3].set(c, info(c).high);
        check(p.getPattern() == expected && face.knob(c).shownValue() == info(c).high, std::string(info(c).name) + " high");
    }
    for (const int mode : {2, 3, 0, 1}) {
        rig.key(Key::filter);
        expected.shape[3].set(Control::filter, mode);
        check(p.getPattern() == expected && face.key(Key::filter).isLit() == (mode != 0), "filter modes");
    }
    for (auto effect : {MasterControl::distortion, MasterControl::compressor}) {
        const auto key = effect == MasterControl::distortion ? Key::distortion : Key::compressor;
        for (const int on : {1, 0}) {
            rig.key(key);
            expected.master.set(effect, on);
            check(p.getPattern() == expected && face.key(key).isLit() == (on != 0), "master switch");
        }
    }
    face.outputKnob().turnBy(-1.0);
    check(p.outputDb() == minOutputDb && p.getPattern() == expected, "output independent");
    rig.key(Key::tempo);
    face.pushEncoder().turn(7);
    expected.tempoBpm = 157;
    check(p.getPattern() == expected && face.mode() == LivePanel::Mode::tempo, "tempo");
    face.pushEncoder().push();
    check(face.mode() == LivePanel::Mode::sound && p.getPattern() == expected, "tempo push");
    Rig plugin(true);
    plugin.key(Key::tempo);
    plugin.key(Key::play);
    check(plugin.panel().mode() == LivePanel::Mode::sound && !plugin.owned->isPlayRequested(), "host transport lockout");
}

void browser() {
    for (bool plugin : {false, true}) {
        Rig rig(plugin);
        auto& p = *rig.owned;
        auto& face = rig.panel();
        auto& encoder = face.pushEncoder();
        const auto source = p.getPattern();
        for (int r = 0; r < rowCount; ++r) {
            face.rowKey(r).press(false);
            auto before = p.getPattern();
            encoder.turn(1);
            const int next = (r + 1) % soundCount;
            check(face.candidate() == next && p.getPattern() == before, "browser changed playing kit");
            encoder.push();
            before.sound[static_cast<std::size_t>(r)] = static_cast<std::uint8_t>(next);
            check(!face.candidate() && p.getPattern() == before, "wrong assignment");
            encoder.turn(1);
            face.rowKey(next).press(false);
            encoder.push();
            check(!face.candidate() && p.getPattern() == before, "stale row");
        }
        for (int path = 0; path < 4; ++path) {
            p.setPattern(source);
            rig.key(Key::mark);
            p.setSound(0, 2);
            encoder.turn(1);
            if (path == 0) p.setPattern(source);
            if (path == 1) p.pressReturn();
            if (path == 2) {
                rig.play(true);
                rig.run(1);
                p.pressReturn();
                rig.run(bar);
                rig.play(false);
                rig.run(32);
            }
            if (path == 3) {
                p.setPattern(source);
                encoder.turn(1); // before the next timer, start on the loaded sound
                check(face.candidate() == 1, "turn after load");
                rig.key(Key::sound);
            }
            encoder.push();
            check(!face.candidate() && p.getPattern() == source, "stale encoder push " + std::to_string(path));
        }
    }
}

void recallOptions() {
    for (bool host : {false, true}) {
        Rig rig(host);
        auto& p = *rig.owned;
        check(p.pressReturn() == Press::noMark, "unexpected mark");
        p.toggleMute(2);
        auto saved = p.getPattern();
        rig.key(Key::mark);
        p.toggleMute(2);
        p.setOutputDb(-12);
        p.setTempo(167);
        p.setNote(2, 119);
        p.setSound(2, 6);
        p.setControl(2, Control::level, -12);
        p.setMaster(MasterControl::compressor, 1);
        p.setStep(3, 9, Step::rest);
        saved.tempoBpm = 167;
        saved.note[2] = 119;
        check(p.pressReturn() == Press::applied && p.getPattern() == saved && p.isMuted(2) && p.outputDb() == -12, "stopped recall scope");
        p.setTempo(150);
        rig.play(true);
        rig.run(200);
        p.setSound(2, 5);
        check(p.pressReturn() == Press::queued && p.pressReturn() == Press::cancelled, "cancel by second press");
        rig.run(bar);
        check(p.getPattern().sound[2] == 5 && !p.returnsApplied(), "cancelled recall still applied");
        rig.key(Key::ret);
        rig.key(Key::mark);
        check(!p.returnPending(), "new mark must cancel pending Return");
        p.setSound(2, 7);
        rig.key(Key::ret);
        rig.play(false);
        rig.run(1);
        check(!p.returnPending() && p.getPattern().sound[2] == 7, "Stop lost variation");
        rig.play(true);
        rig.run(bar);
        check(p.getPattern().sound[2] == 7, "Play after Stop applied Return");
        rig.key(Key::ret);
        rig.run(bar);
        check(p.getPattern().sound[2] == 5 && p.returnsApplied() == 1, "new Mark");
        rig.reopen();
        check(p.hasMark() && p.outputDb() == -12 && p.isMuted(2), "session controls lost on editor reopen");
        juce::MemoryBlock state;
        p.getStateInformation(state);
        Rig second(host);
        second.owned->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
        check(second.owned->getPattern() == p.getPattern() && !second.owned->hasMark() && !second.owned->mutedRows() && second.owned->outputDb() == 0, "persisted session controls");
    }
}

void loadPolicy() {
    for (bool plugin : {false, true}) for (bool byHost : {false, true}) for (bool valid : {false, true}) {
        Rig rig(plugin);
        auto& p = *rig.owned;
        auto file = p.stateXml();
        const auto original = p.getPattern();
        file->getChildElement(0)->setAttribute("sound", valid ? 4 : -1);
        p.mark();
        p.setStep(3, 9, Step::rest);
        p.toggleMute(4);
        p.setOutputDb(-6);
        rig.play(true);
        rig.run(512);
        const auto edited = p.getPattern();
        check(p.pressReturn() == Press::queued, "queue before load");
        rig.load(*file, byHost, valid);
        auto next = original;
        next.sound[0] = 4;
        check(p.outputDb() == -6 && p.hasMark() != valid && p.returnPending() != valid && p.isMuted(4) != valid, "load policy");
        check(p.getPattern() == (valid ? next : edited), "load contents");
        rig.run(bar);
        check(p.getPattern() == (valid ? next : original) && !p.mutedRows(), "downbeat after load");
        check(p.pressReturn() == (valid ? Press::noMark : Press::queued), "Return after load");
    }
}

template <typename T>
T& titled(Rig& rig, const juce::String& title) {
    for (auto* child : rig.window->setupView().getChildren())
        if (auto* box = dynamic_cast<T*>(child); box && child->getTitle() == title) return *box;
    throw std::runtime_error("missing " + title.toStdString());
}

void menuRecall() {
    for (bool plugin : {false, true}) {
        Rig rig(plugin);
        auto& p = *rig.owned;
        const auto initial = p.getPattern();
        rig.window->showPanel(false);
        for (const auto* name : {"Kick sound", "Kick MIDI note", "Voice Filter", "Voice LFO to"}) {
            auto& box = titled<SetupChoice>(rig, name);
            const auto update = [name](Pattern& kit, int value) {
                if (juce::String(name) == "Kick sound") kit.sound[0] = static_cast<std::uint8_t>(value);
                else if (juce::String(name) == "Kick MIDI note") kit.note[0] = static_cast<std::uint8_t>(value);
                else kit.shape[0].set(juce::String(name) == "Voice Filter" ? Control::filter : Control::lfoTarget, value);
            };
            for (int path = 0; path < 4; ++path) for (int choice : {0, 1, 3}) {
                const bool recall = path >= 2;
                if (recall && juce::String(name) == "Kick MIDI note") continue; // notes stay independent
                auto saved = initial;
                update(saved, 1);
                p.setPattern(saved);
                p.mark();
                box.finishPopup(3);
                rig.window->refreshFromProcessor();
                check(box.getSelectedId() == 3, "setup for popup result");
                if (!recall) {
                    const auto xml = p.stateXml();
                    auto* row = xml->getChildElement(0);
                    row->setAttribute(juce::String(name) == "Kick sound" ? "sound" : juce::String(name) == "Kick MIDI note" ? "note" : juce::String(name) == "Voice Filter" ? "filter" : "lfo", 1);
                    rig.load(*xml, path == 1, true);
                } else if (path == 2) p.pressReturn();
                else {
                    rig.play(true);
                    rig.run(1);
                    check(p.pressReturn() == Press::queued, "queue before popup");
                    rig.run(bar);
                }
                check(p.getPattern() == saved && box.getSelectedId() == 3, std::string(name) + " stale precondition " + std::to_string(path));
                box.finishPopup(choice);
                if (choice) update(saved, choice - 1);
                check(p.getPattern() == saved, std::string(name) + " explicit result " + std::to_string(choice) + " after " + std::to_string(path));
                rig.window->refreshFromProcessor();
                check(p.getPattern() == saved, "menu result after refresh");
                if (path == 3) {
                    rig.play(false); // Stop refreshes the panel, so only press it after the popup result.
                    rig.run(32);
                }
            }
        }
    }
}

void typing() {
    for (bool plugin : {false, true}) for (int i = 0; i < 3; ++i) {
        Rig rig(plugin);
        auto& p = *rig.owned;
        rig.window->showPanel(false);
        const auto original = p.getPattern();
        auto changed = original;
        changed.tempoBpm = 120;
        changed.shape[0].set(Control::cutoff, 1400);
        changed.master.set(MasterControl::ratio, 20);
        for (bool stale : {true, false}) for (bool same : {true, false}) for (int end : {0, 1, 2}) {
            p.setPattern(original);
            rig.window->refreshFromProcessor();
            const auto title = i == 0 ? "Tempo" : i == 1 ? "Voice Cutoff" : "Master Ratio";
            auto& knob = titled<juce::Slider>(rig, title);
            juce::Label* box = nullptr;
            for (auto* child : knob.getChildren()) if (auto* label = dynamic_cast<juce::Label*>(child)) box = label;
            check(box != nullptr, "missing slider text box");
            if (!stale) p.setPattern(changed);
            box->showEditor();
            auto* entry = box->getCurrentTextEditor();
            check(entry != nullptr, "typing");
            entry->setText(i == 0 ? (same ? "150" : "211") : i == 1 ? (same ? "1000 Hz" : "211 Hz") : (same ? "4.0:1" : "4.5 : 1"), false);
            if (stale) p.setPattern(changed);
            else rig.window->refreshFromProcessor();
            auto want = changed;
            if (!stale) {
                if (i == 0) want.tempoBpm = same ? 150 : 211;
                if (i == 1) want.shape[0].set(Control::cutoff, same ? 1000 : 211);
                if (i == 2) want.master.set(MasterControl::ratio, same ? 40 : 45);
            }
            if (end == 0) rig.reopen();
            if (end == 1) entry->keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
            if (end == 2) rig.window->showPanel(true);
            check(p.getPattern() == want, std::string(title) + (stale ? " stale" : " fresh") + (same ? " same" : " different") + " end " + std::to_string(end));
            rig.window->showPanel(false);
        }
    }
}

void dimming() {
    Rig rig;
    rig.window->showPanel(false);
    for (int dist : {0, 1}) for (int comp : {0, 1}) {
        rig.owned->setMaster(MasterControl::distortion, dist);
        rig.owned->setMaster(MasterControl::compressor, comp);
        rig.window->refreshFromProcessor();
        for (const auto& c : masterControls) {
            const bool enabled = juce::String(c.name) == "Drive" ? dist != 0 : juce::String(c.name) == "Compressor" || juce::String(c.name) == "Distortion" || comp != 0;
            auto& control = titled<juce::Component>(rig, juce::String("Master ") + c.name);
            check(std::abs(control.getAlpha() - (enabled ? 1.0f : 0.4f)) < 0.01f, std::string("F19 ") + c.name);
        }
    }
}

void reduction() {
    Rig rig(true);
    rig.window->showPanel(false);
    auto& label = titled<juce::Label>(rig, "Gain reduction");
    rig.owned->setMaster(MasterControl::compressor, 1);
    rig.owned->setMaster(MasterControl::threshold, -40);
    rig.window->refreshFromProcessor();
    check(label.getText() == "Gain 0.0 dB", "negative zero");
    rig.play(true);
    rig.run(3000);
    rig.window->refreshFromProcessor();
    check(label.getText().startsWith("Gain -") && rig.owned->gainReductionDb() > 0.2f, "gain meter active");
    for (int n = 0; n < 10; ++n) rig.window->refreshFromProcessor();
    check(label.getText() == "Gain 0.0 dB", "gain meter stuck after callbacks ended");
}

// A relative nudge always uses the restored assignment, even before a display tick.
void arrows() {
    const std::array<int, 4> arrow = {juce::KeyPress::upKey, juce::KeyPress::leftKey, juce::KeyPress::downKey, juce::KeyPress::rightKey};
    int trials = 0, wrong = 0;
    for (bool plugin : {false, true}) {
        Rig rig(plugin);
        auto& p = *rig.owned;
        const auto initial = p.getPattern();
        rig.window->showPanel(false);
        for (const auto* name : {"Kick sound", "Kick MIDI note", "Voice Filter", "Voice LFO to"}) {
            auto& box = titled<SetupChoice>(rig, name);
            const auto select = [name](Pattern& kit, int value) {
                if (juce::String(name) == "Kick sound") kit.sound[0] = static_cast<std::uint8_t>(value);
                else if (juce::String(name) == "Kick MIDI note") kit.note[0] = static_cast<std::uint8_t>(value);
                else kit.shape[0].set(juce::String(name) == "Voice Filter" ? Control::filter : Control::lfoTarget, value);
            };
            for (int path = 0; path < 4; ++path) for (bool refresh : {false, true}) for (int k = 0; k < 4; ++k) {
                if (path >= 2 && juce::String(name) == "Kick MIDI note") continue;
                auto stored = initial;
                select(stored, 1);
                p.setPattern(stored);
                const auto xml = p.stateXml();
                p.mark();
                box.finishPopup(3);
                rig.window->refreshFromProcessor();
                if (path < 2) rig.load(*xml, path == 1, true);
                else if (path == 2) p.pressReturn();
                else {
                    rig.play(true);
                    rig.run(281);
                    p.pressReturn();
                    rig.run(bar);
                }
                check(p.getPattern() == stored && box.getSelectedId() == 3, "arrow precondition");
                if (refresh) rig.window->refreshFromProcessor();
                check(box.keyPressed(juce::KeyPress(arrow[static_cast<std::size_t>(k)])), "arrow ignored");
                select(stored, k < 2 ? 0 : 2);
                ++trials;
                if (p.getPattern() != stored || box.getSelectedId() != (k < 2 ? 1 : 3)) {
                    std::cout << "  wrong " << name << " plugin=" << plugin << " path=" << path << " tick=" << refresh << " arrow=" << k << '\n';
                    ++wrong;
                }
                if (path == 3) {
                    rig.play(false);
                    rig.run(17);
                }
            }
        }
    }
    std::cout << "  " << wrong << " wrong in " << trials << " arrow choices\n";
    check(!wrong && trials == 224, "relative arrow after restore");
}

void popupOrder() {
    for (bool plugin : {false, true}) for (bool laterLoad : {false, true}) {
        Rig rig(plugin);
        auto& p = *rig.owned;
        rig.window->showPanel(false);
        for (const auto* name : {"Kick sound", "Kick MIDI note", "Voice Filter", "Voice LFO to"}) {
            auto& box = titled<SetupChoice>(rig, name);
            const auto before = p.getPattern();
            juce::PopupMenu menu = *box.getRootMenu();
            juce::PopupMenu::MenuItemIterator it(menu, true);
            check(it.next() && it.next(), "no second item");
            auto callback = it.getItem().customCallback;
            check(callback && !callback->menuItemTriggered(), "activation must consume the result");
            auto chosen = p.getPattern();
            check(chosen != before && box.getSelectedId() == 2, "activation deferred");
            if (laterLoad) p.setPattern(before);
            box.finishPopup(0); // JUCE posts a zero result after a consumed activation
            rig.reopen();
            rig.window->showPanel(false);
            check(p.getPattern() == (laterLoad ? before : chosen), "late completion undid a choice or load");
        }
    }
}

struct Changes final : juce::AudioProcessorListener {
    int count = 0;
    bool offThread = false;
    void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override {}
    void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails& d) override {
        if (d.nonParameterStateChanged) {
            ++count;
            offThread |= !juce::MessageManager::getInstance()->isThisTheMessageThread();
        }
    }
};

void pumpFor(int ms) {
    const auto until = GetTickCount64() + static_cast<ULONGLONG>(ms);
    do {
        MSG m{};
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        Sleep(1);
    } while (GetTickCount64() < until);
}

void closedRecall() {
    int wrong = 0;
    for (int mode = 0; mode < 6; ++mode) for (int action = 0; action < 5; ++action) {
        Changes changes;
        Rig rig(true);
        auto& p = *rig.owned;
        p.addListener(&changes);
        const auto original = p.getPattern();
        const auto other = p.stateXml();
        other->getChildElement(0)->setAttribute("sound", 2);
        p.mark();
        rig.play(true);
        rig.run(317);
        if (action != 0) p.setSound(0, 4);
        rig.window->refreshFromProcessor();
        changes.count = 0;
        rig.key(Key::ret);
        if (action == 2) rig.key(Key::ret);
        if (mode == 1 || mode == 2 || mode == 3 || mode == 5) rig.window.reset();
        if (action == 3) rig.load(*other, true, true);
        if (action == 4) rig.play(false);
        if (mode == 3) rig.reopen();
        rig.run(bar);
        if (mode == 2) {
            rig.reopen();
            if (changes.count != (action == 1 ? 1 : 0)) ++wrong; // opening must settle before the timer
        }
        if (mode == 4) rig.window.reset();
        if (mode == 5) { rig.owned.reset(); pumpFor(80); continue; } // no timer may outlive its owner
        if (rig.window) rig.window->refreshFromProcessor();
        pumpFor(100);
        const int beforeReopen = changes.count;
        rig.reopen();
        rig.window->refreshFromProcessor();
        const int expected = action == 1 ? 1 : 0;
        const int sound = action <= 1 ? original.sound[0] : action == 3 ? 2 : 4;
        if (beforeReopen != expected || changes.count != expected || changes.offThread || p.getPattern().sound[0] != sound) {
            ++wrong;
            std::cout << "  mode=" << mode << " action=" << action << " expected=" << expected
                      << " before reopen=" << beforeReopen << " after=" << changes.count << '\n';
        }
        p.removeListener(&changes);
    }
    check(!wrong, "closed or reopened Return notification");
}

Audio midiAtReturn(bool plugin, int mode, int delta, int offset, bool muted, bool simultaneous) {
    Rig rig(plugin);
    auto& p = *rig.owned;
    auto kit = p.getPattern();
    for (auto& row : kit.steps) row.fill(Step::rest);
    if (simultaneous) kit.steps[2][0] = Step::accent;
    p.setPattern(kit);
    if (muted) { p.toggleMute(0); p.toggleMute(1); }
    p.mark();
    if (mode != 0) { p.setSound(0, 4); p.setSound(1, 7); }
    if (mode == 2) p.setStep(2, 0, Step::rest);
    rig.play(true);
    rig.run(317);
    if (mode == 2) p.pressReturn();
    rig.run(bar + delta - 317 - offset);
    juce::AudioBuffer<float> data(2, 2048);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(10, 36, 1.0f), offset);
    if (simultaneous) midi.addEvent(juce::MidiMessage::noteOn(10, 38, 0.8f), offset);
    const auto calls = audiothread::watch([&] { p.processBlock(data, midi); });
    check(calls.names.empty(), "MIDI callback " + calls.names);
    check(p.returnsApplied() == (mode == 2 ? 1u : 0u), "downbeat MIDI recall count");
    return {data.getReadPointer(0), data.getReadPointer(0) + 2048};
}
void boundaryMidi() {
    int n = 0, wrong = 0;
    for (bool plugin : {false, true}) for (int delta : {-1, 0, 1}) for (int offset : {0, 37})
        for (bool muted : {false, true}) for (bool simultaneous : {false, true}) {
            const auto ref = midiAtReturn(plugin, delta < 0 ? 1 : 0, delta, offset, muted, simultaneous);
            const auto got = midiAtReturn(plugin, 2, delta, offset, muted, simultaneous);
            ++n;
            if (got != ref) {
                ++wrong;
                std::cout << "  plugin=" << plugin << " delta=" << delta << " offset=" << offset
                          << " mute=" << muted << " simultaneous=" << simultaneous << '\n';
            }
        }
    std::cout << "  " << wrong << " wrong in " << n << " sample comparisons\n";
    check(!wrong, "MIDI must resolve on the right side of Return");
}

void outOfBlock() {
    for (bool plugin : {false, true}) for (int count : {0, 37}) {
        Rig rig(plugin);
        auto& p = *rig.owned;
        p.mark();
        p.setSound(0, 4);
        rig.play(true);
        rig.run(1);
        p.pressReturn();
        rig.run(bar - 1 - count);
        juce::AudioBuffer<float> buffer(2, count);
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::noteOn(10, 36, 1.0f), count);
        p.processBlock(buffer, midi);
        check(p.returnPending() && p.getPattern().sound[0] == 4, "end event recalled the next block early");
        if (plugin) rig.host.sample += count;
        rig.run(1);
        check(!p.returnPending() && p.getPattern().sound[0] == 0, "missing next-block recall");
    }
}

const test::Case cases[] = {
    {"arrows", arrows}, {"popup_order", popupOrder}, {"closed_recall", closedRecall},
    {"boundary_midi", boundaryMidi}, {"out_of_block", outOfBlock},
    {"layout", layout}, {"panel_keys", panelKeys}, {"fixture", fixture}, {"controls", controls},
    {"browser", browser}, {"recall_options", recallOptions}, {"load_policy", loadPolicy},
    {"menu_recall", menuRecall}, {"typing", typing}, {"dimming", dimming}, {"reduction", reduction}
};
}
int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;
    return ei::perc::test::runCases(cases, argc, argv);
}
