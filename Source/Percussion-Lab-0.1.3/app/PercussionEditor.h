// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "PercussionProcessor.h"
#include <array>
#include <memory>

// Eight rows of sixteen steps. Click: rest → hit → accent → rest. Right-click: rest.
class StepGrid final : public juce::Component {
public:
    explicit StepGrid(PercussionProcessor& p);
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;

    void setPlayhead(int step) noexcept { playhead = step; }
    juce::Rectangle<int> cellBounds(int row, int step) const;
    bool cellAt(juce::Point<int> point, int& row, int& step) const;
    void cycle(int row, int step);
    static ei::perc::Step next(ei::perc::Step s) noexcept;

private:
    PercussionProcessor& proc;
    int playhead = -1;
};

class PercussionEditor final : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit PercussionEditor(PercussionProcessor&);
    ~PercussionEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress&) override;

    // Brings every control in line with the processor (after Open, or a state restore).
    void refreshFromProcessor();
    StepGrid& grid() noexcept { return stepGrid; }

private:
    void timerCallback() override { refreshFromProcessor(); }
    void save();
    void open();

    PercussionProcessor& proc;
    juce::Label title, tempoLabel, status;
    juce::TextButton playButton{"Play"}, stopButton{"Stop"}, starterButton{"Starter pattern"},
        saveButton{"Save..."}, openButton{"Open..."};
    juce::Slider tempo{juce::Slider::IncDecButtons, juce::Slider::TextBoxLeft};
    std::array<juce::Label, ei::perc::rowCount> rowNames;
    std::array<juce::ComboBox, ei::perc::rowCount> sounds, notes;
    // The processor value each menu last showed or sent (-1 before the first refresh). The refresh copies
    // a processor value into a menu only when it differs from this, never because the menu's own display
    // differs: a choice reaches onChange later, through the message queue.
    std::array<int, ei::perc::rowCount> shownSound{}, shownNote{};
    StepGrid stepGrid;
    juce::Rectangle<int> numbersArea;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::File lastFile;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PercussionEditor)
};
