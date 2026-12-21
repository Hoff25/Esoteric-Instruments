// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "PercussionProcessor.h"
#include <array>
#include <memory>
#include <optional>

class LivePanel;

// JUCE ordinarily skips a popup result that equals the displayed ID. A recall between refreshes
// can leave that displayed choice different from the one actually playing.
class SetupChoice final : public juce::ComboBox {
public:
    void bindItems();
    bool keyPressed(const juce::KeyPress&) override;
    void finishPopup(int result);
};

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

// A button that acts inside the event that presses it. JUCE queues a press made with the Return key or a screen
// reader, and one delivered late could undo a newer pattern load.
class PressButton final : public juce::TextButton {
public:
    using juce::TextButton::TextButton;
    void triggerClick() override { if (isEnabled() && onClick) onClick(); }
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
    // The voice whose shaping controls are shown under the rows.
    void selectRow(int row);
    int selectedRow() const noexcept { return selected; }
    void showPanel(bool live);
    LivePanel& panel() noexcept { return *livePanel; }
    juce::Component& setupView() noexcept { return setupPage; }
    static juce::String controlText(ei::perc::Control c, int value);

private:
    void timerCallback() override { refreshFromProcessor(); }
    // Tells the host that the project has unsaved changes once the player has edited the pattern, but not after the
    // host's own loads. The pattern is no host parameter, so a host cannot notice by itself.
    void tellHost(const PercussionProcessor::HostView& host);
    void save();
    void open();

    // Ends any typing in the voice panel now, keeping the value for the selected voice. Pattern loads need no
    // such call: they replace what was being typed (see ValueBox).
    void finishTyping();

    // Sends a control's new value to the processor. A typed one is dropped if a pattern was loaded since typing began.
    template <typename Change>
    void send(Change&& change) { proc.edit(typedSince, change); }

    PercussionProcessor& proc;
    juce::Component setupPage;
    PressButton toPanel{"< Panel"};
    std::unique_ptr<LivePanel> livePanel;
    std::uint32_t lastBlock = 0;
    int idleTicks = 0;
    std::optional<std::uint32_t> typedSince; // set while a typed value is being sent: the loads when typing began
    std::unique_ptr<juce::LookAndFeel> entryLook; // makes the sliders' text boxes and buttons; outlives them
    juce::Label title, tempoLabel, status, hostLabel;
    PressButton playButton{"Play"}, stopButton{"Stop"}, starterButton{"Starter pattern"},
        saveButton{"Save..."}, openButton{"Open..."};
    juce::Slider tempo{juce::Slider::IncDecButtons, juce::Slider::TextBoxLeft};
    std::array<PressButton, ei::perc::rowCount> rowNames; // click one to show that voice's controls
    ei::perc::Pattern told;         // what the host knows: the pattern and its loads at the last tellHost
    std::uint32_t toldLoads = 0;
    bool showingProcessorValues = false; // set while a refresh shows processor values, so the menus send nothing back
    std::array<SetupChoice, ei::perc::rowCount> sounds, notes;
    StepGrid stepGrid;
    // One voice's shaping controls, in the order of ei::perc::controls: a menu for the filter mode and the
    // LFO target, a slider for each of the others.
    int selected = 0;
    juce::Label voiceName;
    PressButton neutralButton{"Neutral voice"};
    std::array<juce::Label, ei::perc::controlCount> controlNames;
    std::array<std::unique_ptr<juce::Component>, ei::perc::controlCount> controlViews;
    void buildVoicePanel();
    // The master effects, in the order of ei::perc::masterControls: a button for each bypass, a knob for the others.
    juce::Label masterName, reduction;
    std::array<juce::Label, ei::perc::masterControlCount> masterNames;
    std::array<std::unique_ptr<juce::Component>, ei::perc::masterControlCount> masterViews;
    void buildMasterPanel();
    static void showControl(juce::Component& view, int value);
    juce::Rectangle<int> numbersArea;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::File lastFile;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PercussionEditor)
};
