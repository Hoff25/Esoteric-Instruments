// SPDX-License-Identifier: AGPL-3.0-only
// The live panel: the instrument as a hardware face, for playing with two hands while the groove runs. Eight row
// keys and Mute, sixteen step keys, one display, one push encoder, six knobs for the selected row and an output
// knob. The full 0.3.1 editor stays available as the setup view.
#pragma once
#include "PercussionProcessor.h"
#include <array>
#include <functional>
#include <memory>
#include <optional>

class PercussionEditor;

// A key with a light and a printed label. It acts as the mouse button goes down, as a hardware key does, and
// reports a right-click as 'secondary'. It never takes the keyboard focus, so the panel's own keys keep working.
class PanelKey final : public juce::Button {
public:
    enum class Light { off, teal, amber };
    enum class Mark { none, dot, triangle };

    PanelKey(const juce::String& label, const juce::String& title);
    std::function<void(bool secondary)> onPress;

    // Body lit (teal), the small light above the label, a hit or accent mark, and a hatched muted look.
    void setLook(bool lit, Light light, Mark mark = Mark::none, bool muted = false);
    bool isLit() const noexcept { return lit; }
    Light light() const noexcept { return lamp; }
    Mark mark() const noexcept { return sign; }
    bool looksMuted() const noexcept { return muted; }
    void press(bool secondary) { if (isEnabled() && onPress) onPress(secondary); }
    void triggerClick() override { press(false); } // the Return key or a screen reader: at once, never queued

protected:
    void clicked(const juce::ModifierKeys& mods) override { press(mods.isPopupMenu()); }
    void paintButton(juce::Graphics&, bool over, bool down) override;

private:
    bool lit = false, muted = false;
    Light lamp = Light::off;
    Mark sign = Mark::none;
};

// A desktop knob for one whole-number setting. A drag moves it from the value it has now, so a knob turned while
// the selected row changes carries on from the new row's value instead of jumping. Double-click: neutral.
class PanelKnob final : public juce::Component {
public:
    PanelKnob(const ei::perc::ControlInfo& about, double middle, const juce::String& title, bool large = false);
    std::function<int()> read;        // the setting now
    std::function<void(int)> write;   // a value the player chose

    void showValue(int v);            // what the setting is, from the panel's refresh
    int shownValue() const noexcept { return shown; }
    void turnBy(double proportion);   // the part of the knob's travel to add
    static constexpr double pixelsForFullTurn = 220.0;

    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override { dragging = false; }
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    juce::NormalisableRange<double> range;
    int neutral = 0, shown = 0, lastWritten = 0;
    double position = 0.0;  // 0 to 1, kept between drag events so that slow drags still move
    float lastY = 0.0f;
    bool dragging = false, bipolar = false, large = false;
};

// The push encoder: endless. A wheel notch or 12 pixels of vertical drag is one detent; a click without a drag
// is a push.
class PanelEncoder final : public juce::Component {
public:
    PanelEncoder();
    std::function<void(int detents)> onTurn;
    std::function<void()> onPush;
    void turn(int detents);
    void push() { if (onPush) onPush(); }

    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    static constexpr float pixelsPerDetent = 12.0f;

private:
    int angle = 0;          // detents turned so far, for the drawing
    float dragStart = 0.0f;
    int dragDetents = 0;
    bool moved = false;
    float wheel = 0.0f;
};

// The one small display: transport and tempo on top, the row and its sound in large letters, and what the encoder
// will change (or the name and value of what was just moved) at the bottom.
class PanelDisplay final : public juce::Component {
public:
    PanelDisplay();
    void show(const juce::String& topLeft, const juce::String& topRight, const juce::String& middle, const juce::String& bottom);
    juce::String line(int index) const; // 0 top, 1 middle, 2 bottom; the top as "left|right"
    void paint(juce::Graphics&) override;

private:
    juce::String left, right, big, small;
};

class LivePanel final : public juce::Component {
public:
    enum class Key { play, tempo, sound, filter, distortion, compressor, mark, ret };
    static constexpr int keyCount = 8;
    enum class Mode { sound, tempo }; // what the encoder changes

    LivePanel(PercussionProcessor&, PercussionEditor&);
    ~LivePanel() override;

    // Brings every light, knob and the display in line with 'p' and the processor. The editor's 30 Hz refresh.
    void refresh(const ei::perc::Pattern& p);
    // The selected row is about to change: a sound browsed for the old row is dropped.
    void rowChanging(int from, int to);
    // The panel's computer keys (the editor passes them on while the panel is shown).
    bool keyPressed(const juce::KeyPress&) override;

    void paint(juce::Graphics&) override;
    void resized() override;

    // For tests and the editor.
    PanelKey& rowKey(int row) noexcept { return rowKeys[static_cast<std::size_t>(row)]; }
    PanelKey& muteKey() noexcept { return mute; }
    PanelKey& stepKey(int step) noexcept { return stepKeys[static_cast<std::size_t>(step)]; }
    PanelKey& key(Key k) noexcept { return functionKeys[static_cast<std::size_t>(k)]; }
    PanelKnob& knob(ei::perc::Control c);
    PanelKnob& outputKnob() noexcept { return *output; }
    PanelEncoder& pushEncoder() noexcept { return encoder; }
    PanelDisplay& display() noexcept { return screen; }
    juce::TextButton& setupButton() noexcept { return toSetup; }
    std::optional<int> candidate() const noexcept { return browsed; }
    Mode mode() const noexcept { return encoderMode; }
    bool muteArmed() const noexcept { return arming; }
    juce::Rectangle<int> cueLight(int step) const; // where the playhead's light for 'step' is drawn

private:
    void pressRow(int row, bool secondary);
    void pressStep(int step, bool secondary);
    void pressKey(Key k);
    void turn(int detents);
    void push();
    void dropCandidate() { browsed.reset(); }
    void say(const juce::String& message); // shown on the display's bottom line for a moment
    int row() const noexcept;

    PercussionProcessor& proc;
    PercussionEditor& editor;
    std::array<PanelKey, keyCount> functionKeys;
    std::array<PanelKey, ei::perc::rowCount> rowKeys;
    PanelKey mute;
    std::array<PanelKey, ei::perc::stepCount> stepKeys;
    std::array<std::unique_ptr<PanelKnob>, 6> knobs;
    std::unique_ptr<PanelKnob> output;
    PanelEncoder encoder;
    PanelDisplay screen;
    juce::TextButton toSetup{"SETUP VIEW >"}; // switching views cannot undo anything, so a queued press is harmless
    juce::Label hint;

    Mode encoderMode = Mode::sound;
    std::optional<int> browsed;           // a sound being browsed for the selected row, not yet heard
    std::uint32_t browsedSinceLoads = 0;  // patternLoads() when browsing began
    bool arming = false;                  // Mute was pressed: the next row key mutes or unmutes that row
    juce::String message;
    juce::uint32 messageUntil = 0;
    bool returnShown = false;             // a Return was queued at the last refresh
    std::uint32_t returnsSeen = 0;
    int playhead = -1;
    juce::Rectangle<int> faceArea, headArea;
    std::array<juce::Rectangle<int>, 6> knobLabels;
    juce::Rectangle<int> outputLabel, encoderLabel;
};
