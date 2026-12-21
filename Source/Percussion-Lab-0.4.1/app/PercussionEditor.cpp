// SPDX-License-Identifier: AGPL-3.0-only
#include "PercussionEditor.h"
#include "LivePanel.h"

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
    proc.edit({}, [&] { proc.setStep(row, step, next(proc.getStep(row, step))); });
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

void SetupChoice::finishPopup(int result) {
    if (isEnabled() && result > 0 && indexOfItemId(result) >= 0) {
        if (result == getSelectedId()) getSelectedIdAsValue().getValueSource().setValue(result);
        else setSelectedId(result);
    }
}

void SetupChoice::bindItems() {
    // JUCE calls this before closing the menu. Consume the item here so a later asynchronous
    // completion cannot replay the choice after a load or lose it on editor destruction.
    struct Selection final : juce::PopupMenu::CustomCallback {
        Selection(SetupChoice* box, int item) : owner(box), id(item) {}
        bool menuItemTriggered() override {
            if (owner) owner->finishPopup(id);
            return false;
        }
        juce::Component::SafePointer<SetupChoice> owner;
        const int id;
    };
    for (juce::PopupMenu::MenuItemIterator it(*getRootMenu(), true); it.next();) {
        auto& item = it.getItem();
        item.customCallback = new Selection(this, item.itemID);
    }
}

bool SetupChoice::keyPressed(const juce::KeyPress& key) {
    // The visible ID may predate a load or a queued recall. A relative gesture starts on the playing kit.
    if (key == juce::KeyPress::upKey || key == juce::KeyPress::leftKey ||
        key == juce::KeyPress::downKey || key == juce::KeyPress::rightKey)
        if (auto* ed = findParentComponentOfClass<PercussionEditor>()) ed->refreshFromProcessor();
    return juce::ComboBox::keyPressed(key);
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
        if (next == id) {
            if (!showingProcessorValues) send(next - 1); // explicit same-item popup result
            return;
        }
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
    ValueBox(const PercussionProcessor& p, std::optional<std::uint32_t>& typedSinceLoad) : proc(p), typedSince(typedSinceLoad) {
        setAccessible(false); // as JUCE's own box
    }

    // The typed value reaches PercussionEditor::send, which drops it if a pattern was loaded since typing began.
    void finish(bool keepText) {
        const juce::ScopedValueSetter<std::optional<std::uint32_t>> typing(typedSince, loadsAtStart);
        hideEditor(!keepText);
    }
    void dropIfStale() { if (proc.patternLoads() != loadsAtStart) hideEditor(true); }

    void inputAttemptWhenModal() override { finish(true); } // a click anywhere else
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override {}

protected:
    juce::TextEditor* createEditorComponent() override {
        // Populate the slider and its text from the current kit before JUCE copies them into this editor.
        // This also makes entering the previous visible value count after a load between timer ticks.
        loadsAtStart = proc.patternLoads();
        if (auto* ed = findParentComponentOfClass<PercussionEditor>()) ed->refreshFromProcessor();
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

    const PercussionProcessor& proc;
    std::optional<std::uint32_t>& typedSince;
    std::uint32_t loadsAtStart = 0;
};

class EntryLook final : public juce::LookAndFeel_V4 {
public:
    EntryLook(const PercussionProcessor& p, std::optional<std::uint32_t>& typedSinceLoad) : proc(p), typedSince(typedSinceLoad) {}
    juce::Label* createSliderTextBox(juce::Slider& slider) override {
        const std::unique_ptr<juce::Label> standard(juce::LookAndFeel_V4::createSliderTextBox(slider));
        auto* box = new ValueBox(proc, typedSince);
        box->setJustificationType(standard->getJustificationType());
        standard->copyAllExplicitColoursTo(*box);
        return box;
    }
    juce::Button* createSliderButton(juce::Slider&, bool isIncrement) override { return new PressButton(isIncrement ? "+" : "-"); }

private:
    const PercussionProcessor& proc;
    std::optional<std::uint32_t>& typedSince;
};

// A word shown instead of a number at one setting.
struct Word {
    int at;
    const char* text;
};
constexpr Word noWord{0, ""};

juce::String shownValue(int n, const ei::perc::ControlInfo& about, Word word) {
    if (*word.text != 0 && n == word.at) return word.text;
    const auto number = about.perUnit == 1 ? juce::String(n) : juce::String(static_cast<double>(n) / about.perUnit, about.perUnit == 10 ? 1 : 2);
    return (about.low == -about.high && n > 0 ? "+" : "") + number + about.unit;
}

// Typed text as a control's value, or 'now' if it is not clearly a number. Both a comma and a point are decimal
// signs. Before three digits they may also mark thousands, so "3,300" leaves a control without decimals as it is.
int typedValue(const juce::String& text, const ei::perc::ControlInfo& about, Word word, int now) {
    auto typed = text.trim();
    if (*word.text != 0 && typed.equalsIgnoreCase(word.text)) return word.at;
    const auto unit = juce::String(about.unit).trim();
    if (unit == ":1" && typed.fromFirstOccurrenceOf(":", false, false).trim() == "1")
        typed = typed.upToFirstOccurrenceOf(":", false, false).trimEnd();
    if (unit.isNotEmpty() && typed.endsWithIgnoreCase(unit)) typed = typed.dropLastCharacters(unit.length()).trimEnd();
    typed = typed.replaceCharacter(',', '.');
    const auto digits = typed.startsWithChar('-') || typed.startsWithChar('+') ? typed.substring(1) : typed;
    if (!digits.containsOnly("0123456789.") || !digits.containsAnyOf("0123456789") || digits.indexOfChar('.') != digits.lastIndexOfChar('.')) return now;
    if (about.perUnit == 1 && digits.fromFirstOccurrenceOf(".", false, false).length() == 3) return now;
    return juce::roundToInt(juce::jlimit<double>(about.low, about.high, typed.getDoubleValue() * about.perUnit));
}

// Every gesture on a knob notifies at once, so nothing is left queued when another voice is selected.
std::unique_ptr<juce::Slider> makeKnob(const ei::perc::ControlInfo& about, double middle, Word word, juce::LookAndFeel& look, std::function<void(int)> send) {
    auto knob = std::make_unique<juce::Slider>(juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow);
    knob->setLookAndFeel(&look);
    knob->setRange(about.low, about.high, 1.0);
    if (middle > 0.0) knob->setSkewFactorFromMidPoint(middle);
    knob->setDoubleClickReturnValue(true, about.neutral);
    knob->textFromValueFunction = [about, word](double v) { return shownValue(juce::roundToInt(v), about, word); };
    knob->valueFromTextFunction = [about, word, k = knob.get()](const juce::String& text) {
        return static_cast<double>(typedValue(text, about, word, juce::roundToInt(k->getValue())));
    };
    knob->setTextBoxStyle(juce::Slider::TextBoxBelow, false, 70, 20);
    knob->updateText(); // JUCE writes it only when the value changes, so a 0 would have no unit
    knob->onValueChange = [send = std::move(send), k = knob.get()] { send(juce::roundToInt(k->getValue())); };
    return knob;
}

template <typename Visit>
void visitValueBox(juce::Component* control, Visit&& visit) {
    if (dynamic_cast<juce::Slider*>(control) == nullptr) return;
    for (auto* child : control->getChildren())
        if (auto* box = dynamic_cast<ValueBox*>(child)) visit(*box);
}
}

PercussionEditor::PercussionEditor(PercussionProcessor& p)
    : AudioProcessorEditor(p), proc(p), entryLook(std::make_unique<EntryLook>(p, typedSince)), stepGrid(p) {
    setWantsKeyboardFocus(true);
    addChildComponent(setupPage);
    setupPage.addAndMakeVisible(toPanel);
    toPanel.onClick = [this] { showPanel(true); };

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
        setupPage.addAndMakeVisible(*l);
    }

    playButton.setClickingTogglesState(false);
    playButton.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff2f8f4e));
    playButton.onClick = [this] { proc.setPlaying(true); };
    stopButton.onClick = [this] { proc.setPlaying(false); };
    starterButton.onClick = [this] { proc.setPattern(ei::perc::starterPattern()); refreshFromProcessor(); };
    saveButton.onClick = [this] { save(); };
    openButton.onClick = [this] { open(); };
    for (auto* b : {&playButton, &stopButton, &starterButton, &saveButton, &openButton}) setupPage.addAndMakeVisible(*b);

    tempo.setLookAndFeel(entryLook.get());
    tempo.setRange(ei::perc::minTempoBpm, ei::perc::maxTempoBpm, 1.0);
    tempo.setTextBoxStyle(juce::Slider::TextBoxLeft, false, 50, 24);
    tempo.setTitle("Tempo");
    tempo.valueFromTextFunction = [this](const juce::String& text) {
        static constexpr ei::perc::ControlInfo about{"tempo", "Tempo", ei::perc::minTempoBpm, ei::perc::maxTempoBpm, 120, " BPM"};
        return static_cast<double>(typedValue(text, about, noWord, juce::roundToInt(tempo.getValue())));
    };
    tempo.onValueChange = [this] { send([this] { proc.setTempo(juce::roundToInt(tempo.getValue())); }); };
    setupPage.addAndMakeVisible(tempo);
    hostLabel.setColour(juce::Label::textColourId, textColour);
    hostLabel.setTitle("Host transport");
    setupPage.addChildComponent(hostLabel);
    if (proc.followsHost()) {
        for (juce::Component* own : {static_cast<juce::Component*>(&playButton), static_cast<juce::Component*>(&stopButton),
                                     static_cast<juce::Component*>(&tempoLabel), static_cast<juce::Component*>(&tempo)}) own->setVisible(false);
        hostLabel.setVisible(true);
        status.setText("Click a step: rest > hit > accent. Right-click: rest. Click a row name to shape that voice.", juce::dontSendNotification);
    }

    for (int r = 0; r < rowCount; ++r) {
        const auto i = static_cast<std::size_t>(r);
        rowNames[i].setButtonText(ei::perc::rowName(r));
        rowNames[i].setTitle(juce::String(ei::perc::rowName(r)) + " voice");
        rowNames[i].setColour(juce::TextButton::buttonColourId, background);
        rowNames[i].setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff3d5a80));
        rowNames[i].onClick = [this, r] { selectRow(r); };
        setupPage.addAndMakeVisible(rowNames[i]);

        for (int s = 0; s < ei::perc::soundCount; ++s) sounds[i].addItem(ei::perc::soundName(s), s + 1);
        sounds[i].setTitle(juce::String(ei::perc::rowName(r)) + " sound");
        sounds[i].bindItems();
        sounds[i].getSelectedIdAsValue().referTo(juce::Value(
            new MenuChoice(showingProcessorValues, [this, r](int sound) { proc.setSound(r, sound); })));
        setupPage.addAndMakeVisible(sounds[i]);

        for (int n = 0; n < 128; ++n)
            notes[i].addItem("Note " + juce::String(n) + "  " + juce::MidiMessage::getMidiNoteName(n, true, true, 3), n + 1);
        notes[i].setTitle(juce::String(ei::perc::rowName(r)) + " MIDI note");
        notes[i].bindItems();
        notes[i].getSelectedIdAsValue().referTo(juce::Value(
            new MenuChoice(showingProcessorValues, [this, r](int note) { proc.setNote(r, note); })));
        setupPage.addAndMakeVisible(notes[i]);
    }
    setupPage.addAndMakeVisible(stepGrid);
    buildVoicePanel();
    buildMasterPanel();

    lastFile = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
                   .getChildFile(juce::String("Percussion Lab pattern") + PercussionProcessor::fileExtension);
    const auto host = proc.hostView();
    proc.finishWatchingReturn(host);
    told = host.now;
    toldLoads = host.loads;
    livePanel = std::make_unique<LivePanel>(proc, *this);
    addAndMakeVisible(*livePanel);
    setSize(1000, 750); // lays everything out, so it comes after the last control is built
    refreshFromProcessor();
    startTimerHz(30);
}

PercussionEditor::~PercussionEditor() {
    stopTimer();
    finishTyping();
    // Check pending before reading the final state. A racing Return is then seen either in this
    // final read or by the processor, with the same baseline on both sides.
    const bool watch = proc.followsHost() && proc.returnPending();
    const auto finalView = proc.hostView();
    tellHost(finalView);
    if (watch) proc.watchReturnAfterClose(finalView);
}

void PercussionEditor::tellHost(const PercussionProcessor::HostView& host) {
    if (host.loads != toldLoads) told = host.loaded; // the host knows what it loaded; only later edits are news
    const bool edited = host.now != told;
    told = host.now;
    toldLoads = host.loads;
    if (edited) proc.updateHostDisplay(juce::AudioProcessorListener::ChangeDetails{}.withNonParameterStateChanged(true));
}

void PercussionEditor::buildVoicePanel() {
    using ei::perc::Control;
    voiceName.setColour(juce::Label::textColourId, textColour);
    voiceName.setFont(juce::FontOptions(15.0f, juce::Font::bold));
    setupPage.addAndMakeVisible(voiceName);
    neutralButton.onClick = [this] {
        finishTyping();
        proc.edit({}, [this] {
            for (std::size_t c = 0; c < ei::perc::controls.size(); ++c)
                proc.setControl(selected, static_cast<Control>(c), ei::perc::controls[c].neutral);
        });
        refreshFromProcessor();
    };
    setupPage.addAndMakeVisible(neutralButton);

    for (std::size_t c = 0; c < ei::perc::controls.size(); ++c) {
        const auto control = static_cast<Control>(c);
        const auto& about = ei::perc::controls[c];
        controlNames[c].setText(about.name, juce::dontSendNotification);
        controlNames[c].setColour(juce::Label::textColourId, textColour);
        controlNames[c].setJustificationType(juce::Justification::centred);
        controlNames[c].setFont(juce::FontOptions(13.0f));
        setupPage.addAndMakeVisible(controlNames[c]);

        if (control == Control::filter || control == Control::lfoTarget) {
            auto menu = std::make_unique<SetupChoice>();
            menu->addItemList(control == Control::filter ? juce::StringArray{"Off", "Low-pass", "Band-pass", "High-pass"}
                                                         : juce::StringArray{"Off", "Cutoff", "Pitch"}, 1);
            menu->bindItems();
            menu->getSelectedIdAsValue().referTo(juce::Value(
                new MenuChoice(showingProcessorValues, [this, control](int choice) { proc.setControl(selected, control, choice); })));
            controlViews[c] = std::move(menu);
        } else {
            const double middle = control == Control::cutoff ? 1000.0 : control == Control::envelopeDecay || control == Control::decay ? 200.0
                                : control == Control::lfoRate ? 400.0 : 0.0;
            const Word word = control == Control::decay ? Word{ei::perc::fullDecay, "Full"} : control == Control::level ? Word{ei::perc::silentLevel, "Silent"} : noWord;
            controlViews[c] = makeKnob(about, middle, word, *entryLook, [this, control](int v) { send([&] { proc.setControl(selected, control, v); }); });
        }
        controlViews[c]->setTitle(juce::String("Voice ") + about.name);
        setupPage.addAndMakeVisible(*controlViews[c]);
    }
}

void PercussionEditor::buildMasterPanel() {
    using ei::perc::MasterControl;
    masterName.setText("Master", juce::dontSendNotification);
    masterName.setFont(juce::FontOptions(15.0f, juce::Font::bold));
    reduction.setTitle("Gain reduction");
    for (auto* l : {&masterName, &reduction}) {
        l->setColour(juce::Label::textColourId, textColour);
        setupPage.addAndMakeVisible(*l);
    }
    for (std::size_t c = 0; c < ei::perc::masterControls.size(); ++c) {
        const auto control = static_cast<MasterControl>(c);
        const auto& about = ei::perc::masterControls[c];
        if (control == MasterControl::distortion || control == MasterControl::compressor) {
            auto button = std::make_unique<PressButton>(about.name);
            button->setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff2f8f4e));
            button->onClick = [this, control, b = button.get()] { // turns over what the button shows
                proc.setMaster(control, b->getToggleState() ? 0 : 1);
                refreshFromProcessor();
            };
            masterViews[c] = std::move(button);
        } else {
            masterNames[c].setText(about.name, juce::dontSendNotification);
            masterNames[c].setColour(juce::Label::textColourId, textColour);
            masterNames[c].setJustificationType(juce::Justification::centred);
            masterNames[c].setFont(juce::FontOptions(13.0f));
            setupPage.addAndMakeVisible(masterNames[c]);
            const double middle = control == MasterControl::ratio ? 50.0 : control == MasterControl::attack ? 100.0 : control == MasterControl::release ? 150.0 : 0.0;
            masterViews[c] = makeKnob(about, middle, noWord, *entryLook, [this, control](int v) { send([&] { proc.setMaster(control, v); }); });
        }
        masterViews[c]->setTitle(juce::String("Master ") + about.name);
        setupPage.addAndMakeVisible(*masterViews[c]);
    }
}

void PercussionEditor::selectRow(int row) {
    if (row < 0 || row >= rowCount) return;
    finishTyping(); // a value still being typed belongs to the voice it was typed for
    livePanel->rowChanging(selected, row);
    selected = row;
    refreshFromProcessor();
}

void PercussionEditor::showPanel(bool live) {
    finishTyping();
    livePanel->setVisible(live);
    setupPage.setVisible(!live);
    if (isShowing()) grabKeyboardFocus();
    refreshFromProcessor();
    repaint();
}

juce::String PercussionEditor::controlText(ei::perc::Control c, int value) {
    using ei::perc::Control;
    const auto word = c == Control::decay ? Word{ei::perc::fullDecay, "Full"}
                    : c == Control::level ? Word{ei::perc::silentLevel, "Silent"} : noWord;
    return shownValue(value, ei::perc::info(c), word);
}

void PercussionEditor::finishTyping() {
    visitValueBox(&tempo, [](ValueBox& box) { box.finish(true); });
    for (auto& view : masterViews) visitValueBox(view.get(), [](ValueBox& box) { box.finish(true); });
    for (auto& view : controlViews) visitValueBox(view.get(), [](ValueBox& box) { box.finish(true); });
}

void PercussionEditor::showControl(juce::Component& view, int value) {
    if (auto* menu = dynamic_cast<juce::ComboBox*>(&view)) {
        if (menu->getSelectedId() != value + 1) menu->setSelectedId(value + 1, juce::dontSendNotification);
    } else if (auto* knob = dynamic_cast<juce::Slider*>(&view)) {
        if (juce::roundToInt(knob->getValue()) != value) knob->setValue(value, juce::dontSendNotification);
    } else if (auto* button = dynamic_cast<juce::Button*>(&view)) {
        button->setToggleState(value != 0, juce::dontSendNotification);
    }
}

void PercussionEditor::refreshFromProcessor() {
    const juce::ScopedValueSetter<bool> quiet(showingProcessorValues, true);
    const auto dropStale = [](ValueBox& box) { box.dropIfStale(); };
    visitValueBox(&tempo, dropStale);
    for (auto& view : controlViews) visitValueBox(view.get(), dropStale);
    for (auto& view : masterViews) visitValueBox(view.get(), dropStale);
    const auto host = proc.hostView();
    const auto& p = host.now;
    if (juce::roundToInt(tempo.getValue()) != p.tempoBpm) tempo.setValue(p.tempoBpm, juce::dontSendNotification);
    for (std::size_t i = 0; i < static_cast<std::size_t>(rowCount); ++i) {
        // A choice is in the processor as soon as its menu shows it (MenuChoice), so a menu that differs
        // from the processor means the processor changed on its own: a pattern load or host state.
        if (sounds[i].getSelectedId() != p.sound[i] + 1) sounds[i].setSelectedId(p.sound[i] + 1, juce::dontSendNotification);
        if (notes[i].getSelectedId() != p.note[i] + 1) notes[i].setSelectedId(p.note[i] + 1, juce::dontSendNotification);
    }
    const auto row = static_cast<std::size_t>(selected);
    for (std::size_t c = 0; c < ei::perc::controls.size(); ++c) {
        showControl(*controlViews[c], p.shape[row].values[c]);
        controlViews[c]->setAlpha(ei::perc::isHeard(p.shape[row], static_cast<ei::perc::Control>(c)) ? 1.0f : 0.4f);
    }
    for (std::size_t c = 0; c < ei::perc::masterControls.size(); ++c) {
        showControl(*masterViews[c], p.master.values[c]);
        masterViews[c]->setAlpha(ei::perc::isHeard(p.master, static_cast<ei::perc::MasterControl>(c)) ? 1.0f : 0.4f);
    }
    const auto block = proc.processedBlocks();
    idleTicks = lastBlock == block ? std::min(idleTicks + 1, 10) : 0;
    lastBlock = block;
    const int tenths = idleTicks == 10 ? 0 : juce::roundToInt(proc.gainReductionDb() * 10.0f);
    const auto gain = tenths == 0 ? juce::String("Gain 0.0 dB") : "Gain -" + juce::String(tenths / 10.0, 1) + " dB";
    reduction.setText(p.master.get(ei::perc::MasterControl::compressor) == 0 ? juce::String() : gain, juce::dontSendNotification);
    if (proc.followsHost())
        hostLabel.setText(proc.hostTempo() > 0.0f ? "Follows the host: " + juce::String(proc.hostTempo(), 1) + " BPM" : juce::String("Follows the host: stopped"), juce::dontSendNotification);
    for (std::size_t i = 0; i < rowNames.size(); ++i) rowNames[i].setToggleState(i == row, juce::dontSendNotification);
    const auto name = "Voice: " + juce::String(ei::perc::rowName(selected));
    if (voiceName.getText() != name) voiceName.setText(name, juce::dontSendNotification);
    playButton.setToggleState(proc.isPlayRequested(), juce::dontSendNotification);
    tellHost(host);
    livePanel->refresh(p);
    stepGrid.setPlayhead(proc.displayedStep());
    stepGrid.repaint();
}

void PercussionEditor::paint(juce::Graphics& g) {
    g.fillAll(background);
    if (!setupPage.isVisible()) return;
    g.setColour(textColour.withAlpha(0.7f));
    g.setFont(juce::FontOptions(12.0f));
    for (int s = 0; s < stepCount; ++s) {
        const auto cell = stepGrid.cellBounds(0, s).translated(stepGrid.getX(), 0);
        g.drawText(juce::String(s + 1), cell.getX(), numbersArea.getY(), cell.getWidth(), numbersArea.getHeight(),
                   juce::Justification::centred);
    }
}

void PercussionEditor::resized() {
    setupPage.setBounds(getLocalBounds());
    if (livePanel) livePanel->setBounds(getLocalBounds());
    auto area = getLocalBounds().reduced(10);
    auto header = area.removeFromTop(36);
    title.setBounds(header.removeFromLeft(216));
    playButton.setBounds(header.removeFromLeft(80).reduced(2));
    stopButton.setBounds(header.removeFromLeft(80).reduced(2));
    header.removeFromLeft(12);
    tempoLabel.setBounds(header.removeFromLeft(40));
    tempo.setBounds(header.removeFromLeft(130).reduced(2));
    hostLabel.setBounds(playButton.getX(), playButton.getY(), tempo.getRight() - playButton.getX(), playButton.getHeight());
    header.removeFromLeft(12);
    starterButton.setBounds(header.removeFromLeft(130).reduced(2));
    saveButton.setBounds(header.removeFromLeft(90).reduced(2));
    openButton.setBounds(header.removeFromLeft(90).reduced(2));
    toPanel.setBounds(header.reduced(2));

    status.setBounds(area.removeFromBottom(28));
    const auto place = [](juce::Rectangle<int> cell, juce::Label& name, juce::Component& view) {
        name.setBounds(cell.removeFromTop(22));
        view.setBounds(dynamic_cast<juce::Slider*>(&view) != nullptr ? cell.reduced(2, 0) : cell.removeFromTop(60).withSizeKeepingCentre(cell.getWidth() - 4, 28));
    };
    auto master = area.removeFromBottom(130);
    auto masterLeft = master.removeFromLeft(140);
    masterName.setBounds(masterLeft.removeFromTop(28));
    reduction.setBounds(masterLeft.removeFromTop(34));
    for (std::size_t c = 0; c < masterViews.size(); ++c)
        place(master.removeFromLeft(dynamic_cast<juce::Slider*>(masterViews[c].get()) != nullptr ? 72 : 120), masterNames[c], *masterViews[c]);

    auto panel = area.removeFromBottom(142).withTrimmedTop(12);
    auto voice = panel.removeFromLeft(140);
    voiceName.setBounds(voice.removeFromTop(28));
    neutralButton.setBounds(voice.removeFromTop(34).reduced(2));
    for (std::size_t c = 0; c < controlViews.size(); ++c) // the menus need room for their longest choice
        place(panel.removeFromLeft(dynamic_cast<juce::Slider*>(controlViews[c].get()) != nullptr ? 70 : 105), controlNames[c], *controlViews[c]);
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
    if (livePanel->isVisible() && livePanel->keyPressed(key)) return true;
    if (key == juce::KeyPress::spaceKey && !proc.followsHost()) {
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
