// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "StandalonePattern.h"

namespace ei::app {
class PatternPanel final : public juce::Component {
public:
    explicit PatternPanel(StandalonePattern& pattern, bool followHost = false) : model(pattern), host(followHost) {
        setComponentID("pattern");
        auto show = [&](juce::Component& item, const juce::String& id) {
            item.setComponentID(id);
            addAndMakeVisible(item);
        };
        if (!host) { show(play,"play"); show(stop,"stop"); show(reset,"reset"); }
        show(tempo,"bpm");
        show(tempoLabel,"tempoLabel"); show(status,"status"); show(selection,"selection");
        show(pitch,"pitch"); show(slide,"slide");
        play.onClick = [&] { model.play(); refresh(); };
        stop.onClick = [&] { model.stop(); refresh(); };
        reset.onClick = [&] { model.resets.fetch_add(1); };
        tempoLabel.setText(host ? "Fallback BPM" : "BPM",juce::dontSendNotification);
        tempo.setSliderStyle(juce::Slider::IncDecButtons);
        tempo.setTextBoxStyle(juce::Slider::TextBoxLeft,false,45,24);
        tempo.setRange(40,300,1);
        tempo.onValueChange = [&] {
            model.edit([&](auto& data) { data.bpm = static_cast<int>(tempo.getValue()); });
        };
        pitch.addItem("Rest",1);
        for (int n = 24; n <= 72; ++n) pitch.addItem(noteName(n),n);
        pitch.onChange = [this] { refresh(); };
        slide.onClick = [&] {
            model.edit([&](auto& data) { data.steps[selected].slide = slide.getToggleState(); });
            refresh();
        };
        for (std::size_t i = 0; i < steps.size(); ++i) {
            show(steps[i],"step" + juce::String(static_cast<int>(i + 1)));
            steps[i].onClick = [this,i] { commitPitch(); selected = i; refresh(); };
        }
        refresh();
    }

    void refresh() {
        commitPitch();
        const auto data = model.copy();
        const int clockFlags = model.hostClock.load();
        const bool running = host ? (clockFlags & StandalonePattern::running) != 0 : (model.transport.load() & 1u) != 0;
        const int current = model.playingStep.load();
        play.setEnabled(!running);
        stop.setEnabled(running);
        reset.setEnabled(running);
        juce::String clockText = running && current >= 0 ? "Playing " + juce::String(current+1) :
                            (running ? "Waiting for step" : "Stopped");
        if (host) {
            if (clockFlags & StandalonePattern::noTransport) clockText = "Waiting for host transport";
            else if (clockFlags & StandalonePattern::unsupported) clockText = "Host tempo or sample rate out of range";
            else if (running) {
                clockText += (clockFlags & StandalonePattern::localPhase) ? " | Local phase" :
                        (clockFlags & StandalonePattern::barAnchor) ? " | 4/4 bar" : " | PPQ grid";
                clockText += (clockFlags & StandalonePattern::localTempo) ? " | Fallback BPM" : " | Host BPM";
            } else clockText = "Host stopped";
            tempo.setEnabled(!running || (clockFlags & StandalonePattern::localTempo));
        }
        status.setText(clockText,juce::dontSendNotification);
        tempo.setValue(data.bpm,juce::dontSendNotification);
        for (std::size_t i = 0; i < steps.size(); ++i) {
            const auto step = data.steps[i];
            const auto number = juce::String(static_cast<int>(i+1)).paddedLeft('0',2);
            auto text = number + "  " + (step.gate ? noteName(step.note) : juce::String("-"));
            if (step.gate && step.slide) text += " >";
            steps[i].setButtonText(text);
            steps[i].setToggleState(i == selected,juce::dontSendNotification);
            const auto ink = running && current == static_cast<int>(i)
                ? juce::Colours::aquamarine : juce::Colours::white;
            steps[i].setColour(juce::TextButton::textColourOffId,ink);
            steps[i].setColour(juce::TextButton::textColourOnId,ink);
        }
        const auto step = data.steps[selected];
        selection.setText("Edit step " + juce::String(static_cast<int>(selected+1)),juce::dontSendNotification);
        displayedPitch = step.gate ? step.note : 1;
        pitch.setSelectedId(displayedPitch,juce::dontSendNotification);
        slide.setToggleState(step.slide,juce::dontSendNotification);
        slide.setEnabled(step.gate);
    }

    void resized() override {
        auto area = getLocalBounds().reduced(6,3);
        auto controls = area.removeFromTop(34);
        if (!host) {
            play.setBounds(controls.removeFromLeft(104).reduced(2));
            for (auto* b : {&stop,&reset}) b->setBounds(controls.removeFromLeft(70).reduced(2));
        }
        tempoLabel.setBounds(controls.removeFromLeft(host ? 96 : 42));
        tempo.setBounds(controls.removeFromLeft(110).reduced(2));
        status.setBounds(controls.reduced(8,0));
        for (int row = 0; row < 2; ++row) {
            auto line = area.removeFromTop(37);
            for (int col = 0; col < 8; ++col)
                steps[static_cast<std::size_t>(row*8+col)].setBounds(
                    line.removeFromLeft(line.getWidth()/(8-col)).reduced(2));
        }
        auto edit = area.reduced(2,4);
        selection.setBounds(edit.removeFromLeft(96));
        pitch.setBounds(edit.removeFromLeft(120));
        slide.setBounds(edit.removeFromLeft(120));
    }
private:
    // The popup changes its value before JUCE delivers onChange. Capture it
    // before repainting the editor or changing which step owns the control.
    void commitPitch() {
        const int id = pitch.getSelectedId();
        if (id == 0 || id == displayedPitch) return;
        model.edit([&](auto& data) {
            auto& step = data.steps[selected];
            step.gate = id != 1;
            if (step.gate) step.note = id;
            else step.slide = false;
        });
        displayedPitch = id;
    }
    int displayedPitch = 0;
    static juce::String noteName(int n) { return juce::MidiMessage::getMidiNoteName(n,true,true,4); }
    StandalonePattern& model;
    bool host;
    std::size_t selected = 0;
    juce::TextButton play{"Play pattern"}, stop{"Stop"}, reset{"Reset"};
    juce::Label tempoLabel, status, selection;
    juce::Slider tempo;
    juce::ComboBox pitch;
    juce::ToggleButton slide{"Slide out"};
    std::array<juce::TextButton,16> steps;
};
}
