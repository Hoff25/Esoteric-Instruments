// SPDX-License-Identifier: AGPL-3.0-only
// Message thread only. Every edit goes through PercussionProcessor::edit, as the setup view's do.
#include "LivePanel.h"
#include "PercussionEditor.h"
#include <cmath>

using ei::perc::Control;
using ei::perc::MasterControl;
using ei::perc::Step;
using ei::perc::rowCount;
using ei::perc::stepCount;

namespace {
const juce::Colour window{0xff17171b}, face{0xff25282b}, faceEdge{0xff3d4247}, keyBody{0xff3a3f45}, keyEdge{0xff555c63},
    teal{0xff2fbf9f}, tealLight{0xff6af2d2}, amber{0xffffad42}, ink{0xffe8eaec}, quietInk{0xffa3abb2}, darkInk{0xff0f1f1b},
    knobBody{0xff1b1e21}, knobRing{0xff33383d}, screenGlass{0xff0a0e0d}, screenInk{0xffa3f7df};

constexpr int flashMs = 1500;

// The eight sounds as the display and the keys print them.
const char* shortName(int sound) noexcept {
    static constexpr const char* names[ei::perc::soundCount] = {"KICK", "SNARE", "CLAP", "CL HAT", "OP HAT", "TOM", "RIM", "BELL"};
    return sound >= 0 && sound < ei::perc::soundCount ? names[sound] : "";
}

const char* filterName(int mode) noexcept {
    static constexpr const char* names[] = {"OFF", "LP", "BP", "HP"};
    return mode >= ei::perc::filterOff && mode <= ei::perc::highPass ? names[mode] : "";
}

juce::String twoDigits(int n) { return juce::String(n).paddedLeft('0', 2); }

juce::FontOptions sans(float size, bool bold = true) { return juce::FontOptions(size, bold ? juce::Font::bold : juce::Font::plain); }
juce::FontOptions mono(float size, bool bold = false) {
    return juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), size, bold ? juce::Font::bold : juce::Font::plain);
}

// The panel's knobs, left to right, as in the design.
struct KnobSpec { Control control; const char* label; double middle; };
constexpr KnobSpec knobSpecs[6] = {{Control::cutoff, "CUTOFF", 1000.0},  {Control::resonance, "RESO", 0.0},
                                   {Control::envelopeAmount, "ENV AMT", 0.0}, {Control::decay, "DECAY", 200.0},
                                   {Control::drive, "DRIVE", 0.0},          {Control::level, "LEVEL", 0.0}};

constexpr ei::perc::ControlInfo outputInfo{"output", "Output", ei::perc::minOutputDb, ei::perc::maxOutputDb, ei::perc::unityOutputDb, " dB"};

void ticks(juce::Graphics& g, juce::Point<float> centre, float inner, float outer, int count, float from, float to) {
    g.setColour(quietInk);
    for (int t = 0; t < count; ++t) {
        const float a = from + (to - from) * static_cast<float>(t) / static_cast<float>(count - 1);
        const auto dir = juce::Point<float>(std::sin(a), -std::cos(a));
        g.drawLine(juce::Line<float>(centre + dir * inner, centre + dir * outer), 1.4f);
    }
}

constexpr float startAngle = -2.36f, endAngle = 2.36f; // 270 degrees of travel
}

// ---- PanelKey ----

PanelKey::PanelKey(const juce::String& label, const juce::String& title) : juce::Button(label) {
    setTitle(title);
    setTriggeredOnMouseDown(true);
    setWantsKeyboardFocus(false);
    setMouseClickGrabsKeyboardFocus(false);
}

void PanelKey::setLook(bool isLitNow, Light lightNow, Mark markNow, bool mutedNow) {
    if (isLitNow == lit && lightNow == lamp && markNow == sign && mutedNow == muted) return;
    lit = isLitNow;
    lamp = lightNow;
    sign = markNow;
    muted = mutedNow;
    repaint();
}

void PanelKey::paintButton(juce::Graphics& g, bool over, bool down) {
    auto r = getLocalBounds().toFloat().reduced(1.5f);
    const bool tall = getHeight() > 80; // a step key: number on top, light in the middle, mark below
    auto body = lit ? teal : keyBody;
    if (down) body = body.darker(0.2f);
    else if (over) body = body.brighter(0.08f);
    if (!isEnabled()) body = body.withMultipliedAlpha(0.45f);
    g.setColour(body);
    g.fillRoundedRectangle(r, 6.0f);
    g.setColour(lit ? tealLight.darker(0.25f) : keyEdge);
    g.drawRoundedRectangle(r, 6.0f, 1.2f);
    if (muted) {
        g.setColour(amber);
        g.drawRoundedRectangle(r.reduced(3.0f), 4.5f, 2.2f);
    }
    const auto legendColour = lit ? darkInk : (isEnabled() ? ink : ink.withAlpha(0.45f));

    const float lampWidth = juce::jmin(34.0f, r.getWidth() * 0.5f);
    const auto lampAt = tall ? juce::Rectangle<float>(r.getCentreX() - lampWidth / 2, r.getY() + r.getHeight() * 0.46f, lampWidth, 7.0f)
                             : juce::Rectangle<float>(r.getCentreX() - lampWidth / 2, r.getY() + 9.0f, lampWidth, 6.0f);
    if (lamp == Light::off) {
        g.setColour(lit ? darkInk.withAlpha(0.6f) : quietInk);
        g.drawRoundedRectangle(lampAt, 3.0f, 1.2f);
    } else {
        g.setColour(lamp == Light::amber ? amber : (lit ? darkInk : tealLight));
        g.fillRoundedRectangle(lampAt.expanded(0.5f), 3.5f);
    }

    g.setColour(legendColour);
    if (tall) {
        g.setFont(mono(15.0f, true));
        g.drawText(getButtonText(), r.withHeight(r.getHeight() * 0.36f).withTrimmedTop(6.0f), juce::Justification::centred);
        const auto at = juce::Point<float>(r.getCentreX(), r.getY() + r.getHeight() * 0.76f);
        if (sign == Mark::dot) g.fillEllipse(juce::Rectangle<float>(9.0f, 9.0f).withCentre(at));
        if (sign == Mark::triangle) {
            juce::Path p;
            p.addTriangle(at.x, at.y - 7.0f, at.x - 8.0f, at.y + 6.0f, at.x + 8.0f, at.y + 6.0f);
            g.fillPath(p);
        }
    } else {
        g.setFont(sans(16.0f));
        g.drawFittedText(getButtonText(), r.withTrimmedTop(18.0f).toNearestInt(), juce::Justification::centred, 1, 0.9f);
    }
}

// ---- PanelKnob ----

PanelKnob::PanelKnob(const ei::perc::ControlInfo& about, double middle, const juce::String& title, bool isLarge)
    : range(about.low, about.high, 1.0), neutral(about.neutral), shown(about.neutral), lastWritten(about.neutral),
      bipolar(about.low == -about.high), large(isLarge) {
    if (middle > 0.0) range.setSkewForCentre(middle);
    setTitle(title);
    setWantsKeyboardFocus(false);
    setMouseClickGrabsKeyboardFocus(false);
    setRepaintsOnMouseActivity(false);
}

void PanelKnob::showValue(int v) {
    if (v == shown) return;
    shown = v;
    repaint();
}

void PanelKnob::turnBy(double proportion) {
    if (!read || !write) return;
    const int now = read();
    if (!dragging || now != lastWritten) position = range.convertTo0to1(now); // changed elsewhere: carry on from there
    position = juce::jlimit(0.0, 1.0, position + proportion);
    const int v = juce::roundToInt(range.convertFrom0to1(position));
    if (v != now) write(v);
    lastWritten = read();
    showValue(lastWritten);
}

void PanelKnob::mouseDown(const juce::MouseEvent& e) {
    lastY = e.position.y;
    dragging = false;
}

void PanelKnob::mouseDrag(const juce::MouseEvent& e) {
    const float moved = lastY - e.position.y;
    lastY = e.position.y;
    if (moved == 0.0f) return;
    turnBy(moved / pixelsForFullTurn);
    dragging = true; // after the first move, so that the first one starts from the setting now
}

void PanelKnob::mouseDoubleClick(const juce::MouseEvent&) {
    if (write) write(neutral);
    if (read) showValue(read());
}

void PanelKnob::mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel) {
    const float delta = std::abs(wheel.deltaY) > std::abs(wheel.deltaX) ? wheel.deltaY : -wheel.deltaX;
    if (delta == 0.0f) return;
    dragging = false;
    turnBy((wheel.isReversed ? -delta : delta) * 0.12);
}

void PanelKnob::paint(juce::Graphics& g) {
    const auto box = getLocalBounds().toFloat();
    const float size = juce::jmin(box.getWidth(), box.getHeight());
    const auto centre = box.getCentre();
    ticks(g, centre, size * 0.42f, size * 0.49f, 11, startAngle, endAngle);
    const float radius = size * 0.36f;
    g.setColour(knobRing);
    g.fillEllipse(juce::Rectangle<float>(radius * 2.0f + 6.0f, radius * 2.0f + 6.0f).withCentre(centre));
    g.setColour(knobBody);
    g.fillEllipse(juce::Rectangle<float>(radius * 2.0f, radius * 2.0f).withCentre(centre));
    const float proportion = static_cast<float>(range.convertTo0to1(shown));
    const float a = startAngle + (endAngle - startAngle) * proportion;
    const auto dir = juce::Point<float>(std::sin(a), -std::cos(a));
    g.setColour(large ? tealLight : ink);
    g.drawLine(juce::Line<float>(centre + dir * (radius * 0.45f), centre + dir * (radius * 0.92f)), large ? 5.0f : 4.0f);
    if (bipolar && shown == 0) {
        g.setColour(quietInk);
        g.fillEllipse(juce::Rectangle<float>(4.0f, 4.0f).withCentre(centre));
    }
}

// ---- PanelEncoder ----

PanelEncoder::PanelEncoder() {
    setTitle("Panel encoder");
    setDescription("Turn to browse sounds or change the tempo; press to commit or finish.");
    setWantsKeyboardFocus(false);
    setMouseClickGrabsKeyboardFocus(false);
}

void PanelEncoder::turn(int detents) {
    if (detents == 0) return;
    angle += detents;
    repaint();
    if (onTurn) onTurn(detents);
}

void PanelEncoder::mouseDown(const juce::MouseEvent& e) {
    dragStart = e.position.y;
    dragDetents = 0;
    moved = false;
}

void PanelEncoder::mouseDrag(const juce::MouseEvent& e) {
    const int total = static_cast<int>(std::trunc((dragStart - e.position.y) / pixelsPerDetent));
    if (total == dragDetents) return;
    moved = true;
    const int step = total - dragDetents;
    dragDetents = total;
    turn(step);
}

void PanelEncoder::mouseUp(const juce::MouseEvent& e) {
    if (!moved && e.mouseWasClicked()) push();
}

void PanelEncoder::mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& w) {
    const float delta = (std::abs(w.deltaY) >= std::abs(w.deltaX) ? w.deltaY : -w.deltaX) * (w.isReversed ? -1.0f : 1.0f);
    if (delta == 0.0f) return;
    if (!w.isSmooth) { // one notch, one detent
        turn(delta > 0.0f ? 1 : -1);
        return;
    }
    wheel += delta;
    const int whole = static_cast<int>(std::trunc(wheel / 0.2f));
    wheel -= static_cast<float>(whole) * 0.2f;
    turn(whole);
}

void PanelEncoder::paint(juce::Graphics& g) {
    const auto box = getLocalBounds().toFloat();
    const float size = juce::jmin(box.getWidth(), box.getHeight());
    const auto centre = box.getCentre();
    ticks(g, centre, size * 0.43f, size * 0.49f, 24, 0.0f, juce::MathConstants<float>::twoPi * 23.0f / 24.0f); // all round: it is endless
    const float radius = size * 0.37f;
    g.setColour(knobRing);
    g.fillEllipse(juce::Rectangle<float>(radius * 2.0f + 6.0f, radius * 2.0f + 6.0f).withCentre(centre));
    g.setColour(knobBody.brighter(0.15f));
    g.fillEllipse(juce::Rectangle<float>(radius * 2.0f, radius * 2.0f).withCentre(centre));
    g.setColour(tealLight);
    g.drawEllipse(juce::Rectangle<float>(radius * 0.9f, radius * 0.9f).withCentre(centre), 3.0f);
    const float a = static_cast<float>(angle) * juce::MathConstants<float>::twoPi / 24.0f;
    const auto dot = centre + juce::Point<float>(std::sin(a), -std::cos(a)) * (radius * 0.75f);
    g.setColour(ink);
    g.fillEllipse(juce::Rectangle<float>(6.0f, 6.0f).withCentre(dot));
}

// ---- PanelDisplay ----

PanelDisplay::PanelDisplay() {
    setTitle("Panel display");
    setOpaque(true);
}

void PanelDisplay::show(const juce::String& topLeft, const juce::String& topRight, const juce::String& middle, const juce::String& bottom) {
    if (topLeft == left && topRight == right && middle == big && bottom == small) return;
    left = topLeft;
    right = topRight;
    big = middle;
    small = bottom;
    repaint();
}

juce::String PanelDisplay::line(int index) const {
    return index == 0 ? left + "|" + right : index == 1 ? big : small;
}

void PanelDisplay::paint(juce::Graphics& g) {
    g.fillAll(face);
    auto r = getLocalBounds().toFloat();
    g.setColour(knobBody);
    g.fillRoundedRectangle(r, 8.0f);
    auto glass = r.reduced(8.0f);
    g.setColour(screenGlass);
    g.fillRoundedRectangle(glass, 4.0f);
    auto text = glass.reduced(12.0f, 8.0f);
    g.setColour(screenInk);
    g.setFont(mono(13.0f, true));
    auto top = text.removeFromTop(18.0f);
    g.drawText(left, top, juce::Justification::centredLeft);
    g.drawText(right, top, juce::Justification::centredRight);
    g.setColour(screenInk.withAlpha(0.7f));
    g.drawLine(text.getX(), text.getY() + 2.0f, text.getRight(), text.getY() + 2.0f, 1.0f);
    g.setColour(screenInk);
    g.setFont(mono(25.0f, true));
    g.drawFittedText(big, text.removeFromTop(44.0f).toNearestInt(), juce::Justification::centredLeft, 1, 0.8f);
    g.setFont(mono(13.0f, true));
    g.drawFittedText(small, text.toNearestInt(), juce::Justification::centredLeft, 1, 0.8f);
}

// ---- LivePanel ----

LivePanel::LivePanel(PercussionProcessor& p, PercussionEditor& e)
    : proc(p), editor(e),
      functionKeys{PanelKey{"PLAY", "Key Play"}, PanelKey{"TEMPO", "Key Tempo"}, PanelKey{"SOUND", "Key Sound"},
                   PanelKey{"FILTER", "Key Filter"}, PanelKey{"DIST", "Key Distortion"}, PanelKey{"COMP", "Key Compressor"},
                   PanelKey{"MARK", "Key Mark"}, PanelKey{"RETURN", "Key Return"}},
      rowKeys{PanelKey{"KICK", "Key Kick"}, PanelKey{"SNARE", "Key Snare"}, PanelKey{"CLAP", "Key Clap"},
              PanelKey{"CL HAT", "Key Closed hat"}, PanelKey{"OP HAT", "Key Open hat"}, PanelKey{"TOM", "Key Tom"},
              PanelKey{"RIM", "Key Rim"}, PanelKey{"BELL", "Key Bell"}},
      mute("MUTE", "Key Mute"),
      stepKeys{PanelKey{"01", "Step 1"}, PanelKey{"02", "Step 2"}, PanelKey{"03", "Step 3"}, PanelKey{"04", "Step 4"},
               PanelKey{"05", "Step 5"}, PanelKey{"06", "Step 6"}, PanelKey{"07", "Step 7"}, PanelKey{"08", "Step 8"},
               PanelKey{"09", "Step 9"}, PanelKey{"10", "Step 10"}, PanelKey{"11", "Step 11"}, PanelKey{"12", "Step 12"},
               PanelKey{"13", "Step 13"}, PanelKey{"14", "Step 14"}, PanelKey{"15", "Step 15"}, PanelKey{"16", "Step 16"}} {
    setTitle("Live panel");
    setOpaque(true);
    setWantsKeyboardFocus(false);

    for (int k = 0; k < keyCount; ++k) {
        functionKeys[static_cast<std::size_t>(k)].onPress = [this, k](bool) { pressKey(static_cast<Key>(k)); };
        addAndMakeVisible(functionKeys[static_cast<std::size_t>(k)]);
    }
    if (proc.followsHost()) { // the host owns Play and the tempo
        key(Key::play).setButtonText("HOST");
        key(Key::play).setEnabled(false);
        key(Key::tempo).setEnabled(false);
    }
    for (int r = 0; r < rowCount; ++r) {
        rowKeys[static_cast<std::size_t>(r)].onPress = [this, r](bool secondary) { pressRow(r, secondary); };
        rowKeys[static_cast<std::size_t>(r)].setDescription(juce::String("Selects ") + ei::perc::rowName(r) + ". After Mute, or with a right-click, mutes or unmutes it.");
        addAndMakeVisible(rowKeys[static_cast<std::size_t>(r)]);
    }
    mute.onPress = [this](bool) {
        arming = !arming;
        say(arming ? "MUTE: PICK A ROW" : "MUTE: NONE PICKED");
        refresh(proc.getPattern());
    };
    addAndMakeVisible(mute);
    for (int s = 0; s < stepCount; ++s) {
        stepKeys[static_cast<std::size_t>(s)].onPress = [this, s](bool secondary) { pressStep(s, secondary); };
        addAndMakeVisible(stepKeys[static_cast<std::size_t>(s)]);
    }

    for (std::size_t k = 0; k < knobs.size(); ++k) {
        const auto spec = knobSpecs[k];
        const auto& about = ei::perc::info(spec.control);
        knobs[k] = std::make_unique<PanelKnob>(about, spec.middle, juce::String("Panel ") + about.name, k == 0);
        knobs[k]->read = [this, spec] { return proc.getPattern().shape[static_cast<std::size_t>(row())].get(spec.control); };
        knobs[k]->write = [this, spec](int v) {
            const int r = row();
            proc.edit({}, [&] { proc.setControl(r, spec.control, v); });
            say(juce::String(spec.label) + " " + PercussionEditor::controlText(spec.control, v));
        };
        addAndMakeVisible(*knobs[k]);
    }
    output = std::make_unique<PanelKnob>(outputInfo, 0.0, "Panel Output");
    output->read = [this] { return proc.outputDb(); };
    output->write = [this](int v) {
        proc.setOutputDb(v);
        say("OUTPUT " + (v <= ei::perc::minOutputDb ? juce::String("SILENT") : (v > 0 ? "+" : "") + juce::String(v) + " dB"));
    };
    addAndMakeVisible(*output);

    encoder.onTurn = [this](int detents) { turn(detents); };
    encoder.onPush = [this] { push(); };
    addAndMakeVisible(encoder);
    addAndMakeVisible(screen);

    toSetup.setTitle("Setup view");
    toSetup.setWantsKeyboardFocus(false);
    toSetup.onClick = [this] { editor.showPanel(false); };
    addAndMakeVisible(toSetup);
    hint.setText(proc.followsHost() ? "Keys: 1-8 rows, M mute, Q-I and A-K steps, arrows turn, Enter push, Z mark, X return"
                                    : "Keys: 1-8 rows, M mute, Q-I and A-K steps, arrows turn, Enter push, Z mark, X return, Space play",
                 juce::dontSendNotification);
    hint.setColour(juce::Label::textColourId, quietInk);
    hint.setFont(sans(13.0f, false));
    addAndMakeVisible(hint);
}

LivePanel::~LivePanel() = default;

int LivePanel::row() const noexcept { return editor.selectedRow(); }

PanelKnob& LivePanel::knob(Control c) {
    for (std::size_t k = 0; k < knobs.size(); ++k)
        if (knobSpecs[k].control == c) return *knobs[k];
    throw std::invalid_argument("the panel has no knob for this control");
}

void LivePanel::say(const juce::String& text) {
    message = text;
    messageUntil = juce::Time::getMillisecondCounter() + flashMs;
}

void LivePanel::rowChanging(int from, int to) {
    if (from != to) {
        dropCandidate();
        message.clear();
    }
}

void LivePanel::pressRow(int r, bool secondary) {
    if (arming || secondary) { // Mute, then a row: only that row, and the selection stays
        arming = false;
        proc.toggleMute(r);
        say(juce::String(shortName(r)) + (proc.isMuted(r) ? " MUTED" : " ON"));
        refresh(proc.getPattern());
        return;
    }
    editor.selectRow(r); // refreshes
}

void LivePanel::pressStep(int s, bool secondary) {
    const int r = row();
    proc.edit({}, [&] { proc.setStep(r, s, secondary ? Step::rest : StepGrid::next(proc.getStep(r, s))); });
    editor.refreshFromProcessor();
}

void LivePanel::pressKey(Key k) {
    const int r = row();
    switch (k) {
        case Key::play:
            if (!proc.followsHost()) proc.setPlaying(!proc.isPlayRequested());
            break;
        case Key::tempo:
            if (proc.followsHost()) break;
            dropCandidate();
            encoderMode = encoderMode == Mode::tempo ? Mode::sound : Mode::tempo;
            say(encoderMode == Mode::tempo ? "TURN FOR TEMPO" : "TURN FOR SOUND");
            break;
        case Key::sound: // back to browsing sounds; a sound being browsed is dropped
            dropCandidate();
            encoderMode = Mode::sound;
            say("TURN FOR SOUND");
            break;
        case Key::filter: {
            int mode = ei::perc::filterOff;
            proc.edit({}, [&](const ei::perc::Pattern& p) {
                mode = (p.shape[static_cast<std::size_t>(r)].get(Control::filter) + 1) % (ei::perc::highPass + 1);
                proc.setControl(r, Control::filter, mode);
            });
            say(juce::String("FILTER ") + filterName(mode));
            break;
        }
        case Key::distortion:
        case Key::compressor: {
            const auto control = k == Key::distortion ? MasterControl::distortion : MasterControl::compressor;
            int on = 0;
            proc.edit({}, [&](const ei::perc::Pattern& p) {
                on = p.master.get(control) == 0 ? 1 : 0;
                proc.setMaster(control, on);
            });
            say(juce::String(k == Key::distortion ? "DIST " : "COMP ") + (on != 0 ? "ON" : "OFF"));
            break;
        }
        case Key::mark:
            proc.mark();
            say("MARKED");
            break;
        case Key::ret:
            switch (proc.pressReturn()) {
                case PercussionProcessor::ReturnPress::noMark: say("NOTHING MARKED"); break;
                case PercussionProcessor::ReturnPress::queued: say("RETURN AT 01"); break;
                case PercussionProcessor::ReturnPress::cancelled: say("RETURN CANCELLED"); break;
                case PercussionProcessor::ReturnPress::applied: say("RETURNED"); break;
                case PercussionProcessor::ReturnPress::busy: say("RETURNING"); break;
            }
            returnsSeen = proc.returnsApplied();
            returnShown = proc.returnPending();
            break;
    }
    editor.refreshFromProcessor();
}

void LivePanel::turn(int detents) {
    if (encoderMode == Mode::tempo) {
        int bpm = 0;
        proc.edit({}, [&](const ei::perc::Pattern& p) {
            bpm = juce::jlimit(ei::perc::minTempoBpm, ei::perc::maxTempoBpm, p.tempoBpm + detents);
            proc.setTempo(bpm);
        });
        say("TEMPO " + juce::String(bpm) + " BPM");
        editor.refreshFromProcessor();
        return;
    }
    // Browsing: what the row plays does not change until the encoder is pressed.
    const auto generation = proc.patternLoads();
    if (browsed && browsedSinceLoads != generation) dropCandidate();
    const auto p = proc.getPattern();
    const int now = p.sound[static_cast<std::size_t>(row())];
    if (!browsed) browsedSinceLoads = generation;
    const int from = browsed ? *browsed : now;
    const int next = ((from + detents) % ei::perc::soundCount + ei::perc::soundCount) % ei::perc::soundCount;
    if (next == now) browsed.reset();
    else browsed = next;
    message.clear();
    refresh(p);
}

void LivePanel::push() {
    if (encoderMode == Mode::tempo) {
        encoderMode = Mode::sound;
        say("TEMPO SET");
        refresh(proc.getPattern());
        return;
    }
    if (!browsed) return;
    const int r = row(), sound = *browsed;
    browsed.reset();
    // Dropped if a pattern was loaded or a Return came back since browsing began.
    const bool done = proc.edit(browsedSinceLoads, [&] { proc.setSound(r, sound); });
    say(done ? juce::String("LOADED ") + shortName(sound) : juce::String("NOT LOADED"));
    editor.refreshFromProcessor();
}

bool LivePanel::keyPressed(const juce::KeyPress& press) {
    const auto c = juce::CharacterFunctions::toLowerCase(press.getTextCharacter());
    if (press.getModifiers().isCommandDown() || press.getModifiers().isAltDown()) return false;
    if (c >= '1' && c <= '8') { rowKey(static_cast<int>(c - '1')).press(false); return true; }
    static constexpr const char* steps = "qwertyuiasdfghjk";
    for (int s = 0; s < stepCount; ++s)
        if (c == static_cast<juce::juce_wchar>(steps[s])) { stepKey(s).press(false); return true; }
    if (c == 'm') { mute.press(false); return true; }
    if (c == 'z') { key(Key::mark).press(false); return true; }
    if (c == 'x') { key(Key::ret).press(false); return true; }
    if (press.isKeyCode(juce::KeyPress::rightKey) || press.isKeyCode(juce::KeyPress::upKey)) { encoder.turn(1); return true; }
    if (press.isKeyCode(juce::KeyPress::leftKey) || press.isKeyCode(juce::KeyPress::downKey)) { encoder.turn(-1); return true; }
    if (press.isKeyCode(juce::KeyPress::returnKey)) { encoder.push(); return true; }
    return false;
}

void LivePanel::refresh(const ei::perc::Pattern& p) {
    const auto now = juce::Time::getMillisecondCounter();
    const bool blink = (now / 250) % 2 == 0;
    const int r = row();
    const auto i = static_cast<std::size_t>(r);
    const auto& shape = p.shape[i];

    // A sound being browsed is stale once a pattern was loaded or a Return came back.
    if (browsed && proc.patternLoads() != browsedSinceLoads) browsed.reset();

    // A queued Return that the audio thread put back, or that Stop cancelled.
    const bool pending = proc.returnPending();
    if (returnShown && !pending) say(proc.returnsApplied() != returnsSeen ? "RETURNED" : "RETURN CANCELLED");
    returnShown = pending;
    returnsSeen = proc.returnsApplied();

    const bool playing = proc.followsHost() ? proc.hostTempo() > 0.0f : proc.isPlayRequested();
    key(Key::play).setLook(playing, playing ? PanelKey::Light::teal : PanelKey::Light::off);
    key(Key::tempo).setLook(encoderMode == Mode::tempo, encoderMode == Mode::tempo ? PanelKey::Light::teal : PanelKey::Light::off);
    key(Key::sound).setLook(encoderMode == Mode::sound, browsed && blink ? PanelKey::Light::amber : (encoderMode == Mode::sound ? PanelKey::Light::teal : PanelKey::Light::off));
    const bool filtering = shape.get(Control::filter) != ei::perc::filterOff;
    key(Key::filter).setLook(filtering, filtering ? PanelKey::Light::teal : PanelKey::Light::off);
    const bool dist = p.master.get(MasterControl::distortion) != 0, comp = p.master.get(MasterControl::compressor) != 0;
    key(Key::distortion).setLook(dist, dist ? PanelKey::Light::teal : PanelKey::Light::off);
    key(Key::compressor).setLook(comp, comp ? PanelKey::Light::teal : PanelKey::Light::off);
    key(Key::mark).setLook(false, proc.hasMark() ? PanelKey::Light::teal : PanelKey::Light::off);
    key(Key::ret).setLook(pending, pending ? (blink ? PanelKey::Light::amber : PanelKey::Light::off) : PanelKey::Light::off);

    for (int k = 0; k < rowCount; ++k) {
        const bool muted = proc.isMuted(k);
        rowKey(k).setLook(k == r, muted ? PanelKey::Light::amber : (k == r ? PanelKey::Light::teal : PanelKey::Light::off), PanelKey::Mark::none, muted);
    }
    mute.setLook(false, arming ? PanelKey::Light::amber : PanelKey::Light::off, PanelKey::Mark::none, arming);

    for (int s = 0; s < stepCount; ++s) {
        const Step v = p.steps[i][static_cast<std::size_t>(s)];
        stepKey(s).setLook(v != Step::rest, v != Step::rest ? PanelKey::Light::teal : PanelKey::Light::off,
                           v == Step::accent ? PanelKey::Mark::triangle : v == Step::hit ? PanelKey::Mark::dot : PanelKey::Mark::none);
    }
    const int head = proc.displayedStep();
    if (head != playhead) {
        if (playhead >= 0) repaint(cueLight(playhead).expanded(2));
        playhead = head;
        if (playhead >= 0) repaint(cueLight(playhead).expanded(2));
    }

    for (std::size_t k = 0; k < knobs.size(); ++k) {
        knobs[k]->showValue(shape.get(knobSpecs[k].control));
        knobs[k]->setAlpha(ei::perc::isHeard(shape, knobSpecs[k].control) ? 1.0f : 0.4f);
    }
    output->showValue(proc.outputDb());

    // The display.
    const juce::String transport = proc.followsHost() ? (playing ? "HOST PLAY" : "HOST STOP") : (playing ? "PLAY" : "STOP");
    const juce::String bpm = proc.followsHost() ? (playing ? juce::String(proc.hostTempo(), 1) + " BPM" : juce::String("--- BPM"))
                                                : juce::String(p.tempoBpm) + " BPM" + (encoderMode == Mode::tempo ? " <" : "");
    const auto middle = twoDigits(r + 1) + " " + shortName(p.sound[i]) + (proc.isMuted(r) ? " M" : "");
    juce::String bottom;
    if (now < messageUntil && message.isNotEmpty()) bottom = message;
    else if (arming) bottom = "MUTE: PICK A ROW";
    else if (encoderMode == Mode::tempo) bottom = "TEMPO / PUSH TO END";
    else if (browsed) bottom = juce::String("PUSH TO LOAD ") + shortName(*browsed);
    else bottom = juce::String("VOICE / ") + filterName(shape.get(Control::filter));
    screen.show(transport, bpm, middle, bottom);
}

juce::Rectangle<int> LivePanel::cueLight(int step) const {
    const auto keyArea = stepKeys[static_cast<std::size_t>(juce::jlimit(0, stepCount - 1, step))].getBounds();
    return juce::Rectangle<int>(keyArea.getCentreX() - 5, keyArea.getY() - 16, 10, 10);
}

void LivePanel::resized() {
    auto all = getLocalBounds();
    auto foot = all.removeFromBottom(36);
    faceArea = all.reduced(8);
    toSetup.setBounds(foot.removeFromLeft(170).reduced(10, 4));
    hint.setBounds(foot.reduced(8, 4));

    auto inner = faceArea.reduced(22, 12);
    headArea = inner.removeFromTop(132);
    auto head = headArea;
    auto outputColumn = head.removeFromRight(96);
    output->setBounds(outputColumn.withSizeKeepingCentre(78, 78).withY(head.getY() + 14));
    outputLabel = {outputColumn.getX() - 10, output->getBottom() + 4, outputColumn.getWidth() + 20, 18};
    head.removeFromRight(14);
    auto encoderColumn = head.removeFromRight(116);
    encoder.setBounds(encoderColumn.withSizeKeepingCentre(104, 104).withY(head.getY() + 2));
    encoderLabel = {encoderColumn.getX(), encoder.getBottom() + 4, encoderColumn.getWidth(), 18};
    head.removeFromRight(26);
    screen.setBounds(head.removeFromRight(246).withSizeKeepingCentre(246, 120));

    inner.removeFromTop(24);
    auto knobRow = inner.removeFromTop(140);
    const int knobWidth = knobRow.getWidth() / static_cast<int>(knobs.size());
    for (std::size_t k = 0; k < knobs.size(); ++k) {
        auto column = k + 1 == knobs.size() ? knobRow : knobRow.removeFromLeft(knobWidth);
        const int size = k == 0 ? 118 : 104;
        knobs[k]->setBounds(column.withSizeKeepingCentre(size, size).withY(column.getY() + (k == 0 ? 0 : 7)));
        knobLabels[k] = {column.getX(), column.getY() + 118, column.getWidth(), 20};
    }

    inner.removeFromTop(28);
    auto functions = inner.removeFromTop(66);
    const int functionWidth = functions.getWidth() / keyCount;
    for (int k = 0; k < keyCount; ++k)
        functionKeys[static_cast<std::size_t>(k)].setBounds((k + 1 == keyCount ? functions : functions.removeFromLeft(functionWidth)).reduced(7, 0));
    inner.removeFromTop(20);
    auto rows = inner.removeFromTop(66);
    const int rowWidth = rows.getWidth() / (rowCount + 1);
    for (int k = 0; k < rowCount; ++k) rowKeys[static_cast<std::size_t>(k)].setBounds(rows.removeFromLeft(rowWidth).reduced(6, 0));
    mute.setBounds(rows.reduced(6, 0));

    inner.removeFromTop(46); // group lines and the playhead's cue lights
    auto steps = inner.removeFromTop(100);
    const int groupWidth = steps.getWidth() / 4;
    for (int group = 0; group < 4; ++group) {
        auto area = group == 3 ? steps : steps.removeFromLeft(groupWidth);
        constexpr int keyWidth = 50, gap = 8;
        int x = area.getX() + (area.getWidth() - (4 * keyWidth + 3 * gap)) / 2;
        for (int k = 0; k < 4; ++k, x += keyWidth + gap)
            stepKeys[static_cast<std::size_t>(group * 4 + k)].setBounds(x, area.getY(), keyWidth, area.getHeight());
    }
}

void LivePanel::paint(juce::Graphics& g) {
    g.fillAll(window);
    const auto f = faceArea.toFloat();
    g.setColour(face);
    g.fillRoundedRectangle(f, 14.0f);
    g.setColour(faceEdge);
    g.drawRoundedRectangle(f, 14.0f, 2.0f);
    g.setColour(quietInk.withAlpha(0.5f));
    for (const auto corner : {f.getTopLeft(), f.getTopRight(), f.getBottomLeft(), f.getBottomRight()}) {
        const auto at = corner + juce::Point<float>(corner.x < f.getCentreX() ? 16.0f : -16.0f, corner.y < f.getCentreY() ? 16.0f : -16.0f);
        g.drawEllipse(juce::Rectangle<float>(10.0f, 10.0f).withCentre(at), 1.2f);
        g.drawLine(at.x - 3.0f, at.y + 3.0f, at.x + 3.0f, at.y - 3.0f, 1.2f);
    }

    // Maker and name.
    const auto h = headArea.toFloat();
    juce::Path mark;
    mark.addQuadrilateral(h.getX() + 10.0f, h.getY() + 10.0f, h.getX() + 66.0f, h.getY() + 10.0f, h.getX() + 56.0f, h.getY() + 44.0f, h.getX(), h.getY() + 44.0f);
    g.setColour(teal);
    g.fillPath(mark);
    g.setColour(face);
    g.setFont(sans(26.0f));
    g.drawText("EI", juce::Rectangle<float>(h.getX() + 4.0f, h.getY() + 10.0f, 60.0f, 34.0f), juce::Justification::centred);
    g.setColour(ink);
    g.setFont(sans(15.0f));
    g.drawText("ESOTERIC INSTRUMENTS", juce::Rectangle<float>(h.getX() + 80.0f, h.getY() + 16.0f, 260.0f, 22.0f), juce::Justification::centredLeft);
    g.setFont(sans(40.0f));
    g.drawText("PERCUSSION LAB", juce::Rectangle<float>(h.getX(), h.getY() + 52.0f, 420.0f, 48.0f), juce::Justification::centredLeft);
    g.setColour(teal);
    for (int k = 0; k < 5; ++k) {
        const float x = h.getX() + static_cast<float>(k) * 9.0f;
        g.drawLine(x, h.getY() + 120.0f, x + 6.0f, h.getY() + 108.0f, 3.0f);
    }
    g.setFont(mono(14.0f, true));
#ifdef JucePlugin_VersionString
    g.drawText("EIGHT VOICE SAMPLER  " JucePlugin_VersionString, juce::Rectangle<float>(h.getX() + 56.0f, h.getY() + 104.0f, 320.0f, 20.0f), juce::Justification::centredLeft);
#else
    g.drawText("EIGHT VOICE SAMPLER", juce::Rectangle<float>(h.getX() + 56.0f, h.getY() + 104.0f, 320.0f, 20.0f), juce::Justification::centredLeft);
#endif

    g.setColour(ink);
    g.setFont(sans(14.0f));
    g.drawText("PUSH", encoderLabel, juce::Justification::centred);
    g.drawText("OUTPUT", outputLabel, juce::Justification::centred);
    for (std::size_t k = 0; k < knobs.size(); ++k) g.drawText(knobSpecs[k].label, knobLabels[k], juce::Justification::centred);

    // Dividers between the head, the knobs and the keys.
    g.setColour(faceEdge);
    const float left = static_cast<float>(faceArea.getX() + 30), right = static_cast<float>(faceArea.getRight() - 30);
    g.drawLine(left, static_cast<float>(headArea.getBottom() + 12), right, static_cast<float>(headArea.getBottom() + 12), 1.0f);
    const float underKnobs = static_cast<float>(key(Key::play).getY() - 15);
    g.drawLine(left, underKnobs, right, underKnobs, 1.0f);

    // Four groups of four, each under a line; the playhead's cue light sits between the line and the key.
    for (int group = 0; group < 4; ++group) {
        const auto first = stepKeys[static_cast<std::size_t>(group * 4)].getBounds(), last = stepKeys[static_cast<std::size_t>(group * 4 + 3)].getBounds();
        g.setColour(group % 2 == 0 ? teal : quietInk.withAlpha(0.6f));
        g.fillRect(juce::Rectangle<int>(first.getX(), first.getY() - 28, last.getRight() - first.getX(), 3));
    }
    for (int s = 0; s < stepCount; ++s) {
        const auto light = cueLight(s).toFloat();
        g.setColour(s == playhead ? amber : knobBody);
        g.fillEllipse(light);
        g.setColour(s == playhead ? amber.brighter(0.4f) : keyEdge);
        g.drawEllipse(light, 1.0f);
    }

    // The legend under the steps.
    const auto last = stepKeys[stepCount - 1].getBounds();
    auto legend = juce::Rectangle<int>(stepKeys[0].getX(), last.getBottom() + 10, last.getRight() - stepKeys[0].getX(), 20);
    g.setColour(quietInk);
    g.setFont(mono(13.0f, true));
    g.drawText("DOT = HIT   TRIANGLE = ACCENT   RIGHT-CLICK = REST   AMBER LIGHT = PLAYHEAD   AMBER FRAME = MUTED", legend, juce::Justification::centredLeft);
}
