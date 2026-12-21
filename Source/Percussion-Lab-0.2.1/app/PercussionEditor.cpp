// SPDX-License-Identifier: AGPL-3.0-only
#include "PercussionEditor.h"

using ei::perc::Step;
using ei::perc::rowCount;
using ei::perc::stepCount;

namespace {
const juce::Colour background{0xff17171b};
const juce::Colour restDark{0xff2b2b33}, restLight{0xff383842};
const juce::Colour hitColour{0xffc8862a}, accentColour{0xffffd25e};
const juce::Colour textColour{0xffd8d8de};
}

// ---- StepGrid ----

StepGrid::StepGrid(PercussionProcessor& p) : proc(p) {
    setTitle("Step grid");
    setDescription("Eight rows of sixteen steps. Click a step to cycle rest, hit and accent; right-click for rest.");
}

juce::Rectangle<int> StepGrid::cellBounds(int row, int step) const {
    const float w = static_cast<float>(getWidth()) / stepCount;
    const float h = static_cast<float>(getHeight()) / rowCount;
    return juce::Rectangle<float>(step * w, row * h, w, h).reduced(3.0f).toNearestInt();
}

bool StepGrid::cellAt(juce::Point<int> point, int& row, int& step) const {
    if (!getLocalBounds().contains(point)) return false;
    step = juce::jlimit(0, stepCount - 1, point.x * stepCount / juce::jmax(1, getWidth()));
    row = juce::jlimit(0, rowCount - 1, point.y * rowCount / juce::jmax(1, getHeight()));
    return true;
}

Step StepGrid::next(Step s) noexcept {
    return s == Step::rest ? Step::hit : s == Step::hit ? Step::accent : Step::rest;
}

void StepGrid::cycle(int row, int step) {
    proc.setStep(row, step, next(proc.getStep(row, step)));
    repaint();
}

void StepGrid::mouseDown(const juce::MouseEvent& e) {
    int row = 0, step = 0;
    if (!cellAt(e.getPosition(), row, step)) return;
    if (e.mods.isPopupMenu()) proc.setStep(row, step, Step::rest);
    else cycle(row, step);
    repaint();
}

void StepGrid::paint(juce::Graphics& g) {
    for (int r = 0; r < rowCount; ++r) {
        for (int s = 0; s < stepCount; ++s) {
            const auto cell = cellBounds(r, s).toFloat();
            const Step v = proc.getStep(r, s);
            const auto base = (s / 4) % 2 == 0 ? restDark : restLight;
            g.setColour(v == Step::accent ? accentColour : v == Step::hit ? hitColour : base);
            g.fillRoundedRectangle(cell, 4.0f);
            if (v == Step::accent) {
                g.setColour(juce::Colours::black.withAlpha(0.75f));
                g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
                g.drawText("A", cell, juce::Justification::centred);
            }
        }
    }
    if (playhead >= 0 && playhead < stepCount) {
        const auto top = cellBounds(0, playhead).toFloat();
        const auto bottom = cellBounds(rowCount - 1, playhead).toFloat();
        g.setColour(juce::Colours::white.withAlpha(0.85f));
        g.drawRoundedRectangle(top.getUnion(bottom).expanded(2.0f), 5.0f, 2.0f);
    }
}

// ---- PercussionEditor ----

namespace {
// A row menu's selected ID, sent to the processor the moment the menu selects it. JUCE assigns a ComboBox's
// selected-ID Value inside setSelectedId, for popup, keyboard and wheel choices alike, before it queues any
// notification (juce_ComboBox.cpp:268-282). onChange would run only later, from the message queue: after
// the next audio block, and after a pattern load made meanwhile, which it would overwrite.
class MenuChoice final : public juce::Value::ValueSource {
public:
    MenuChoice(const bool& showingProcessorValuesFlag, std::function<void(int)> sendChoice)
        : showingProcessorValues(showingProcessorValuesFlag), send(std::move(sendChoice)) {}

    juce::var getValue() const override { return id; }
    void setValue(const juce::var& newValue) override {
        const int next = static_cast<int>(newValue);
        if (next == id) return;
        id = next;
        if (!showingProcessorValues) send(id - 1); // a choice, not the refresh showing the processor's value
        sendChangeMessage(false);
    }

private:
    int id = 0; // 1-based item ID; 0 until the first refresh
    const bool& showingProcessorValues;
    std::function<void(int)> send;
};

// The text box of a knob or the tempo. JUCE's own box saves typed text from a message it posts after Return or
// loss of focus (juce_TextEditor.cpp:622 and 1987), so it could overwrite a pattern loaded in between. Here
// typing ends inside the key or focus event. Typed text counts from that moment, and a pattern load replaces
// whatever was still being typed.
class ValueBox final : public juce::Label {
public:
    explicit ValueBox(const PercussionProcessor& p) : proc(p) { setAccessible(false); } // as JUCE's own box

    void finish(bool keepText) { hideEditor(!keepText || isStale()); }
    void dropIfStale() { if (isStale()) hideEditor(true); }

    void inputAttemptWhenModal() override { finish(true); } // a click anywhere else
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override {}

protected:
    juce::TextEditor* createEditorComponent() override {
        loadsAtStart = proc.patternLoads();
        const std::unique_ptr<juce::TextEditor> standard(juce::Label::createEditorComponent());
        auto* entry = new Entry(*this);
        entry->applyFontToAllText(getLookAndFeel().getLabelFont(*this));
        standard->copyAllExplicitColoursTo(*entry);
        return entry;
    }

private:
    // finish() deletes the Entry, so it comes last in each handler. JUCE allows for that after both events.
    class Entry final : public juce::TextEditor {
    public:
        explicit Entry(ValueBox& b) : box(b) {}
        bool keyPressed(const juce::KeyPress& key) override {
            const bool keep = key == juce::KeyPress::returnKey;
            if (!keep && !key.isKeyCode(juce::KeyPress::escapeKey)) return juce::TextEditor::keyPressed(key);
            box.finish(keep);
            return true;
        }
        void focusLost(FocusChangeType cause) override {
            juce::TextEditor::focusLost(cause);
            box.finish(true);
        }

    private:
        ValueBox& box;
    };

    bool isStale() const { return proc.patternLoads() != loadsAtStart; }

    const PercussionProcessor& proc;
    std::uint32_t loadsAtStart = 0;
};

class EntryLook final : public juce::LookAndFeel_V4 {
public:
    explicit EntryLook(const PercussionProcessor& p) : proc(p) {}
    juce::Label* createSliderTextBox(juce::Slider& slider) override {
        const std::unique_ptr<juce::Label> standard(juce::LookAndFeel_V4::createSliderTextBox(slider));
        auto* box = new ValueBox(proc);
        box->setJustificationType(standard->getJustificationType());
        standard->copyAllExplicitColoursTo(*box);
        return box;
    }
    juce::Button* createSliderButton(juce::Slider&, bool isIncrement) override { return new PressButton(isIncrement ? "+" : "-"); }

private:
    const PercussionProcessor& proc;
};

template <typename Visit>
void visitValueBox(juce::Component* control, Visit&& visit) {
    if (dynamic_cast<juce::Slider*>(control) == nullptr) return;
    for (auto* child : control->getChildren())
        if (auto* box = dynamic_cast<ValueBox*>(child)) visit(*box);
}
}

PercussionEditor::PercussionEditor(PercussionProcessor& p)
    : AudioProcessorEditor(p), proc(p), entryLook(std::make_unique<EntryLook>(p)), stepGrid(p) {
    setWantsKeyboardFocus(true);

#ifdef JucePlugin_VersionString
    title.setText("PERCUSSION LAB " JucePlugin_VersionString, juce::dontSendNotification);
#else
    title.setText("PERCUSSION LAB", juce::dontSendNotification);
#endif
    title.setFont(juce::FontOptions(18.0f, juce::Font::bold));
    tempoLabel.setText("BPM", juce::dontSendNotification);
    tempoLabel.setJustificationType(juce::Justification::centredRight);
    status.setText("Click a step: rest > hit > accent. Right-click: rest. Space: play or stop. Click a row name to shape that voice.", juce::dontSendNotification);
    for (auto* l : {&title, &tempoLabel, &status}) {
        l->setColour(juce::Label::textColourId, textColour);
        addAndMakeVisible(*l);
    }

    playButton.setClickingTogglesState(false);
    playButton.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff2f8f4e));
    playButton.onClick = [this] { proc.setPlaying(true); };
    stopButton.onClick = [this] { proc.setPlaying(false); };
    starterButton.onClick = [this] { proc.setPattern(ei::perc::starterPattern()); refreshFromProcessor(); };
    saveButton.onClick = [this] { save(); };
    openButton.onClick = [this] { open(); };
    for (auto* b : {&playButton, &stopButton, &starterButton, &saveButton, &openButton}) addAndMakeVisible(*b);

    tempo.setLookAndFeel(entryLook.get());
    tempo.setRange(ei::perc::minTempoBpm, ei::perc::maxTempoBpm, 1.0);
    tempo.setTextBoxStyle(juce::Slider::TextBoxLeft, false, 50, 24);
    tempo.setTitle("Tempo");
    tempo.onValueChange = [this] { proc.setTempo(juce::roundToInt(tempo.getValue())); };
    addAndMakeVisible(tempo);

    for (int r = 0; r < rowCount; ++r) {
        const auto i = static_cast<std::size_t>(r);
        rowNames[i].setButtonText(ei::perc::rowName(r));
        rowNames[i].setTitle(juce::String(ei::perc::rowName(r)) + " voice");
        rowNames[i].setColour(juce::TextButton::buttonColourId, background);
        rowNames[i].setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff3d5a80));
        rowNames[i].onClick = [this, r] { selectRow(r); };
        addAndMakeVisible(rowNames[i]);

        for (int s = 0; s < ei::perc::soundCount; ++s) sounds[i].addItem(ei::perc::soundName(s), s + 1);
        sounds[i].setTitle(juce::String(ei::perc::rowName(r)) + " sound");
        sounds[i].getSelectedIdAsValue().referTo(juce::Value(
            new MenuChoice(showingProcessorValues, [this, r](int sound) { proc.setSound(r, sound); })));
        addAndMakeVisible(sounds[i]);

        for (int n = 0; n < 128; ++n)
            notes[i].addItem("Note " + juce::String(n) + "  " + juce::MidiMessage::getMidiNoteName(n, true, true, 3), n + 1);
        notes[i].setTitle(juce::String(ei::perc::rowName(r)) + " MIDI note");
        notes[i].getSelectedIdAsValue().referTo(juce::Value(
            new MenuChoice(showingProcessorValues, [this, r](int note) { proc.setNote(r, note); })));
        addAndMakeVisible(notes[i]);
    }
    addAndMakeVisible(stepGrid);
    buildVoicePanel();

    lastFile = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
                   .getChildFile(juce::String("Percussion Lab pattern") + PercussionProcessor::fileExtension);
    setSize(1000, 620); // lays everything out, so it comes after the last control is built
    refreshFromProcessor();
    startTimerHz(30);
}

PercussionEditor::~PercussionEditor() { stopTimer(); }

void PercussionEditor::buildVoicePanel() {
    using ei::perc::Control;
    voiceName.setColour(juce::Label::textColourId, textColour);
    voiceName.setFont(juce::FontOptions(15.0f, juce::Font::bold));
    addAndMakeVisible(voiceName);
    neutralButton.onClick = [this] {
        finishTyping();
        for (std::size_t c = 0; c < ei::perc::controls.size(); ++c)
            proc.setControl(selected, static_cast<Control>(c), ei::perc::controls[c].neutral);
        refreshFromProcessor();
    };
    addAndMakeVisible(neutralButton);

    for (std::size_t c = 0; c < ei::perc::controls.size(); ++c) {
        const auto control = static_cast<Control>(c);
        const auto& about = ei::perc::controls[c];
        controlNames[c].setText(about.name, juce::dontSendNotification);
        controlNames[c].setColour(juce::Label::textColourId, textColour);
        controlNames[c].setJustificationType(juce::Justification::centred);
        controlNames[c].setFont(juce::FontOptions(13.0f));
        addAndMakeVisible(controlNames[c]);

        if (control == Control::filter || control == Control::lfoTarget) {
            auto menu = std::make_unique<juce::ComboBox>();
            menu->addItemList(control == Control::filter ? juce::StringArray{"Off", "Low-pass", "Band-pass", "High-pass"}
                                                         : juce::StringArray{"Off", "Cutoff", "Pitch"}, 1);
            menu->getSelectedIdAsValue().referTo(juce::Value(
                new MenuChoice(showingProcessorValues, [this, control](int choice) { proc.setControl(selected, control, choice); })));
            controlViews[c] = std::move(menu);
        } else {
            // Every slider gesture notifies at once, so nothing is left queued when another voice is selected.
            auto slider = std::make_unique<juce::Slider>(juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow);
            slider->setLookAndFeel(entryLook.get());
            slider->setRange(about.low, about.high, 1.0);
            if (control == Control::cutoff) slider->setSkewFactorFromMidPoint(1000.0);
            if (control == Control::envelopeDecay || control == Control::decay) slider->setSkewFactorFromMidPoint(200.0);
            if (control == Control::lfoRate) slider->setSkewFactorFromMidPoint(400.0);
            slider->setDoubleClickReturnValue(true, about.neutral);
            slider->textFromValueFunction = [control](double v) {
                const int n = juce::roundToInt(v);
                if (control == Control::cutoff) return juce::String(n) + " Hz";
                if (control == Control::envelopeAmount) return (n > 0 ? "+" : "") + juce::String(n) + " st";
                if (control == Control::decay && n >= ei::perc::fullDecay) return juce::String("Full");
                if (control == Control::envelopeDecay || control == Control::decay) return juce::String(n) + " ms";
                if (control == Control::level) return n <= ei::perc::silentLevel ? juce::String("Silent") : juce::String(n) + " dB";
                if (control == Control::lfoRate) return juce::String(n / 100.0, 2) + " Hz";
                return juce::String(n) + " %";
            };
            slider->valueFromTextFunction = [control, about](const juce::String& text) {
                if (text.trim().equalsIgnoreCase("Full") || text.trim().equalsIgnoreCase("Silent"))
                    return static_cast<double>(control == Control::decay ? about.high : about.low);
                return text.getDoubleValue() * (control == Control::lfoRate ? 100.0 : 1.0);
            };
            slider->setTextBoxStyle(juce::Slider::TextBoxBelow, false, 72, 20);
            slider->updateText(); // JUCE writes it only when the value changes, so a 0 would have no unit
            slider->onValueChange = [this, control, s = slider.get()] { proc.setControl(selected, control, juce::roundToInt(s->getValue())); };
            controlViews[c] = std::move(slider);
        }
        controlViews[c]->setTitle(juce::String("Voice ") + about.name);
        addAndMakeVisible(*controlViews[c]);
    }
}

void PercussionEditor::selectRow(int row) {
    if (row < 0 || row >= rowCount) return;
    finishTyping(); // a value still being typed belongs to the voice it was typed for
    selected = row;
    refreshFromProcessor();
}

void PercussionEditor::finishTyping() {
    for (auto& view : controlViews) visitValueBox(view.get(), [](ValueBox& box) { box.finish(true); });
}

void PercussionEditor::showControl(std::size_t index, int value) {
    if (auto* menu = dynamic_cast<juce::ComboBox*>(controlViews[index].get())) {
        if (menu->getSelectedId() != value + 1) menu->setSelectedId(value + 1, juce::dontSendNotification);
    } else if (auto* slider = dynamic_cast<juce::Slider*>(controlViews[index].get())) {
        if (juce::roundToInt(slider->getValue()) != value) slider->setValue(value, juce::dontSendNotification);
    }
}

void PercussionEditor::refreshFromProcessor() {
    const juce::ScopedValueSetter<bool> quiet(showingProcessorValues, true);
    const auto dropStale = [](ValueBox& box) { box.dropIfStale(); };
    visitValueBox(&tempo, dropStale);
    for (auto& view : controlViews) visitValueBox(view.get(), dropStale);
    const auto p = proc.getPattern();
    if (juce::roundToInt(tempo.getValue()) != p.tempoBpm) tempo.setValue(p.tempoBpm, juce::dontSendNotification);
    for (std::size_t i = 0; i < static_cast<std::size_t>(rowCount); ++i) {
        // A choice is in the processor as soon as its menu shows it (MenuChoice), so a menu that differs
        // from the processor means the processor changed on its own: a pattern load or host state.
        if (sounds[i].getSelectedId() != p.sound[i] + 1) sounds[i].setSelectedId(p.sound[i] + 1, juce::dontSendNotification);
        if (notes[i].getSelectedId() != p.note[i] + 1) notes[i].setSelectedId(p.note[i] + 1, juce::dontSendNotification);
    }
    const auto row = static_cast<std::size_t>(selected);
    for (std::size_t c = 0; c < ei::perc::controls.size(); ++c) {
        showControl(c, p.shape[row].values[c]);
        controlViews[c]->setAlpha(ei::perc::isHeard(p.shape[row], static_cast<ei::perc::Control>(c)) ? 1.0f : 0.4f);
    }
    for (std::size_t i = 0; i < rowNames.size(); ++i) rowNames[i].setToggleState(i == row, juce::dontSendNotification);
    const auto name = "Voice: " + juce::String(ei::perc::rowName(selected));
    if (voiceName.getText() != name) voiceName.setText(name, juce::dontSendNotification);
    playButton.setToggleState(proc.isPlayRequested(), juce::dontSendNotification);
    stepGrid.setPlayhead(proc.displayedStep());
    stepGrid.repaint();
}

void PercussionEditor::paint(juce::Graphics& g) {
    g.fillAll(background);
    g.setColour(textColour.withAlpha(0.7f));
    g.setFont(juce::FontOptions(12.0f));
    for (int s = 0; s < stepCount; ++s) {
        const auto cell = stepGrid.cellBounds(0, s).translated(stepGrid.getX(), 0);
        g.drawText(juce::String(s + 1), cell.getX(), numbersArea.getY(), cell.getWidth(), numbersArea.getHeight(),
                   juce::Justification::centred);
    }
}

void PercussionEditor::resized() {
    auto area = getLocalBounds().reduced(10);
    auto header = area.removeFromTop(36);
    title.setBounds(header.removeFromLeft(230));
    playButton.setBounds(header.removeFromLeft(80).reduced(2));
    stopButton.setBounds(header.removeFromLeft(80).reduced(2));
    header.removeFromLeft(12);
    tempoLabel.setBounds(header.removeFromLeft(40));
    tempo.setBounds(header.removeFromLeft(130).reduced(2));
    header.removeFromLeft(12);
    starterButton.setBounds(header.removeFromLeft(130).reduced(2));
    saveButton.setBounds(header.removeFromLeft(90).reduced(2));
    openButton.setBounds(header.removeFromLeft(90).reduced(2));

    status.setBounds(area.removeFromBottom(28));
    auto panel = area.removeFromBottom(142).withTrimmedTop(12);
    auto voice = panel.removeFromLeft(140);
    voiceName.setBounds(voice.removeFromTop(28));
    neutralButton.setBounds(voice.removeFromTop(34).reduced(2));
    const int controlWidth = panel.getWidth() / ei::perc::controlCount;
    for (std::size_t c = 0; c < controlViews.size(); ++c) {
        auto cell = panel.removeFromLeft(controlWidth);
        controlNames[c].setBounds(cell.removeFromTop(22));
        controlViews[c]->setBounds(dynamic_cast<juce::ComboBox*>(controlViews[c].get()) != nullptr
                                       ? cell.removeFromTop(60).withSizeKeepingCentre(controlWidth - 4, 28) : cell.reduced(2, 0));
    }
    numbersArea = area.removeFromTop(22);
    auto left = area.removeFromLeft(345);
    const int rowHeight = area.getHeight() / rowCount;
    for (std::size_t i = 0; i < static_cast<std::size_t>(rowCount); ++i) {
        auto row = left.removeFromTop(rowHeight).reduced(0, 6);
        rowNames[i].setBounds(row.removeFromLeft(100));
        sounds[i].setBounds(row.removeFromLeft(115).reduced(2, 0));
        notes[i].setBounds(row.removeFromLeft(125).reduced(2, 0));
    }
    stepGrid.setBounds(area.withHeight(rowHeight * rowCount));
    numbersArea.setX(stepGrid.getX());
}

bool PercussionEditor::keyPressed(const juce::KeyPress& key) {
    if (key == juce::KeyPress::spaceKey) {
        proc.setPlaying(!proc.isPlayRequested());
        return true;
    }
    return false;
}

void PercussionEditor::save() {
    chooser = std::make_unique<juce::FileChooser>("Save the pattern", lastFile, juce::String("*") + PercussionProcessor::fileExtension);
    const auto mode = juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                     | juce::FileBrowserComponent::warnAboutOverwriting;
    chooser->launchAsync(mode, [this](const juce::FileChooser& fc) {
        auto file = fc.getResult();
        if (file == juce::File()) return;
        if (!file.hasFileExtension(PercussionProcessor::fileExtension)) file = file.withFileExtension(PercussionProcessor::fileExtension);
        if (proc.stateXml()->writeTo(file)) {
            lastFile = file;
            status.setText("Saved " + file.getFullPathName(), juce::dontSendNotification);
        } else {
            status.setText("Could not save " + file.getFullPathName(), juce::dontSendNotification);
        }
    });
}

void PercussionEditor::open() {
    chooser = std::make_unique<juce::FileChooser>("Open a pattern", lastFile, juce::String("*") + PercussionProcessor::fileExtension);
    const auto mode = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles;
    chooser->launchAsync(mode, [this](const juce::FileChooser& fc) {
        const auto file = fc.getResult();
        if (file == juce::File()) return;
        const auto xml = juce::parseXML(file);
        if (xml && proc.loadStateXml(*xml)) {
            lastFile = file;
            status.setText("Opened " + file.getFullPathName(), juce::dontSendNotification);
            refreshFromProcessor();
        } else {
            status.setText("Not opened: " + file.getFileName() + " is not a PERCUSSION LAB pattern", juce::dontSendNotification);
        }
    });
}
