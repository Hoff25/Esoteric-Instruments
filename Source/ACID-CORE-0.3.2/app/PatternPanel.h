// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "StandalonePattern.h"
#include "PanelStyle.h"

namespace ei::app {
// Commit the actual choice when ComboBox assigns its Value. onChange may
// arrive after a load or never arrive at all if the host closes the editor.
// Programmatic display refreshes are explicitly read-only.
class Choice final : public juce::ComboBox {
    struct Selection final : juce::Value::ValueSource {
        explicit Selection(std::function<void(int)> f) : selected(std::move(f)) {}
        juce::var getValue() const override { return id; }
        void setValue(const juce::var& v) override {
            id=v;
            if (!displaying && id>0) selected(id);
            sendChangeMessage(true);
        }
        std::function<void(int)> selected;
        int id=0;
        bool displaying=false;
    };
    // ComboBox ignores a result equal to its label. A load or downbeat
    // can change the model while the menu is open. Handle the item at
    // activation, before JUCE posts the modal completion, and consume it.
    struct ItemChoice final : juce::PopupMenu::CustomCallback {
        ItemChoice(Choice& box,int item) : owner(&box), id(item) {}
        bool menuItemTriggered() override {
            if (owner && owner->isEnabled()) {
                owner->sync();
                owner->setSelectedId(id);
            }
            return false;
        }
        juce::Component::SafePointer<Choice> owner;
        const int id;
    };
    std::function<int()> read;
public:
    void bind(std::function<int()> current,std::function<void(int)> f) {
        read=std::move(current);
        getSelectedIdAsValue().referTo(juce::Value(new Selection(std::move(f))));
    }
    void addChoice(const juce::String& name,int id) {
        juce::PopupMenu::Item item(name);
        item.itemID=id;
        item.customCallback=new ItemChoice(*this,id);
        getRootMenu()->addItem(std::move(item));
    }
    bool keyPressed(const juce::KeyPress& key) override {
        if (key==juce::KeyPress::upKey || key==juce::KeyPress::leftKey ||
            key==juce::KeyPress::downKey || key==juce::KeyPress::rightKey) sync();
        return juce::ComboBox::keyPressed(key);
    }
    void sync() { display(read()); }
    void display(int id) {
        auto& s=static_cast<Selection&>(getSelectedIdAsValue().getValueSource());
        const juce::ScopedValueSetter<bool> guard(s.displaying,true);
        setSelectedId(id,juce::dontSendNotification);
    }
};

class Encoder final : public juce::Component {
public:
    Encoder() {
        setWantsKeyboardFocus(true);
        setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
    }
    std::function<void(int)> turn;
    std::function<void()> push;
    void mouseDown(const juce::MouseEvent&) override { dragged = false; offset = 0; repaint(); }
    void mouseUp(const juce::MouseEvent& e) override {
        if (!dragged && e.mouseWasClicked() && push) push();
        repaint();
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        const int distance = e.getDistanceFromDragStartX() - e.getDistanceFromDragStartY();
        const int value = distance / (e.mods.isShiftDown() ? 20 : 8);
        if (value != offset) { dragged = true; turn(value-offset); offset = value; }
    }
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& d) override {
        if (d.deltaY != 0) turn(d.deltaY>0 ? 1 : -1);
    }
    bool keyPressed(const juce::KeyPress& k) override {
        if (k == juce::KeyPress::upKey || k == juce::KeyPress::rightKey) turn(1);
        else if (k == juce::KeyPress::downKey || k == juce::KeyPress::leftKey) turn(-1);
        else if (k == juce::KeyPress::returnKey || k == juce::KeyPress::spaceKey) push();
        else return false;
        return true;
    }
    void mouseEnter(const juce::MouseEvent&) override { repaint(); }
    void mouseExit(const juce::MouseEvent&) override { repaint(); }
    void paint(juce::Graphics& g) override {
        g.addTransform(juce::AffineTransform::scale((float)getWidth()/108));
        panel::rotary(g,54,51, isMouseButtonDown()?32.f:35.f,0,false,true,
                      isMouseOver() || hasKeyboardFocus(false));
        panel::text(g,"PUSH",{0,100,108,20},15,panel::cream);
    }
private:
    int offset=0;
    bool dragged=false;
};

// Label compares an edit against the underlying displayed text when closing.
// Synchronise before creation so typing the pre-load value is a real change.
class EntryLabel final : public juce::Label {
public:
    std::function<void()> prepareEntry;
    juce::TextEditor* createEditorComponent() override {
        if (prepareEntry) prepareEntry();
        return juce::Label::createEditorComponent();
    }
};

class Tempo final : public juce::Slider {
public:
    explicit Tempo(StandalonePattern& p) : model(p) {}
    void prepareEntry() {
        editLoad=model.loaded.load();
        setValue(model.copy().bpm,juce::dontSendNotification);
    }
    void sync(int bpm) {
        // Slider::setValue discards an active text editor when its underlying
        // value changes. A new edit can start before the first post-load tick.
        for (auto* child:getChildren()) {
            auto* box=dynamic_cast<juce::Label*>(child);
            if (!box || !box->isBeingEdited()) continue;
            if (editLoad==model.loaded.load()) return;
            hideTextBox(true);
            break;
        }
        if (!isMouseButtonDown()) setValue(bpm,juce::dontSendNotification);
    }
    double getValueFromText(const juce::String& s) override {
        if (editLoad!=model.loaded.load()) return getValue();
        return juce::Slider::getValueFromText(s);
    }
private:
    StandalonePattern& model;
    unsigned editLoad=0;
};

class PatternPanel final : public juce::Component {
public:
    explicit PatternPanel(StandalonePattern& pattern, bool followHost = false)
        : model(pattern), host(followHost), tempo(pattern) {
        setComponentID("pattern");
        auto show = [&](juce::Component& item, const juce::String& id) {
            item.setComponentID(id);
            addAndMakeVisible(item);
        };
        if (!host) { show(play,"play"); show(stop,"stop"); show(reset,"reset"); }
        else { show(hostKey,"host"); hostKey.setEnabled(false); }
        show(tempoKey,"tempo"); show(gate,"gate"); show(slide,"slide");
        show(mark,"mark"); show(recall,"return"); show(encoder,"encoder");
        show(tempo,"bpm"); show(status,"status"); show(pitch,"pitch");
        play.onClick = [&] { model.play(); refresh(); };
        stop.onClick = [&] { model.stop(); refresh(); };
        reset.setButtonText("Reset");
        reset.onClick = [&] { model.resets.fetch_add(1); };
        tempo.setSliderStyle(juce::Slider::IncDecButtons);
        tempo.setTextBoxStyle(juce::Slider::TextBoxLeft,false,49,26);
        tempo.setRange(40,300,1);
        tempo.onValueChange = [&] {
            model.edit([&](auto& data) { data.bpm = static_cast<int>(tempo.getValue()); });
            refresh();
        };
        tempoKey.onClick = [&] { tempoMode=!tempoMode; hintUntil=0; refresh(); };
        encoder.push = [&] {
            hintUntil=0;
            if (tempoMode) tempoMode=false;
            else octave=!octave;
            refresh();
        };
        encoder.turn = [this](int distance) {
            hintUntil=0;
            if (tempoMode) {
                if (tempo.isEnabled()) model.edit([&](auto& data) {
                    data.bpm = std::clamp(data.bpm+distance,40,300);
                });
            } else {
                model.edit([&](auto& data) {
                    auto& note = data.steps[selected].note;
                    note = std::clamp(note+distance*(octave?12:1),24,72);
                });
            }
            refresh();
        };
        gate.onClick = [this] {
            model.edit([&](auto& data) {
                auto& step = data.steps[selected];
                step.gate = !step.gate;
                if (!step.gate) step.slide = false;
            });
            hintUntil=0;
            refresh();
        };
        pitch.bind([this] {
            const auto step=model.copy().steps[selected];
            return step.gate?step.note:1;
        },[this](int id) {
            model.edit([&](auto& data) {
                auto& step=data.steps[selected];
                step.gate=id!=1;
                if (step.gate) step.note=id;
                else step.slide=false;
            });
        });
        pitch.addChoice("Rest",1);
        for (int n=24; n<=72; ++n) pitch.addChoice(noteName(n),n);
        pitch.onChange = [this] { hintUntil=0; refresh(); };
        slide.onClick = [this] {
            model.edit([&](auto& data) {
                auto& step = data.steps[selected];
                step.slide = step.gate && slide.getToggleState();
            });
            hintUntil=0;
            refresh();
        };
        mark.onClick = [this] { model.mark(); flash("MARK STORED"); refresh(); };
        recall.onClick = [this] {
            const bool cancel = model.queued();
            model.toggleReturn(isRunning());
            if (model.queued()) hintUntil=0;
            else flash(cancel ? "CANCELLED" : "RESTORED");
            refresh();
        };
        for (std::size_t i=0; i<steps.size(); ++i) {
            show(steps[i],"step"+juce::String(static_cast<int>(i+1)));
            steps[i].step=true;
            steps[i].setButtonText(number(i));
            steps[i].onClick = [this,i] { selected=i; hintUntil=0; refresh(); };
        }
        status.setJustificationType(juce::Justification::centredLeft);
        status.setColour(juce::Label::textColourId,panel::quiet);
        refresh();
    }
    void flash(const juce::String& text) {
        hintUntil=juce::Time::getMillisecondCounterHiRes()+1050.0;
        hint=text;
        repaintScreen();
    }
    void refresh() {
        const auto data=model.copy();
        const auto loaded=model.loaded.load();
        if (loaded!=lastLoad) { hintUntil=0; lastLoad=loaded; tempoMode=false; }
        model.flushToneChanges();
        const int clockFlags=model.hostClock.load();
        const bool running=isRunning();
        const int current=model.playingStep.load();
        play.setVisible(!host && !running);
        stop.setVisible(!host && running);
        reset.setEnabled(running);
        stop.display(running); hostKey.display(running);
        const bool fallback = (clockFlags & StandalonePattern::localTempo) || model.hostBpmTenths.load()==0;
        const bool tempoAllowed = !host || !running || fallback;
        if (!tempoAllowed) tempoMode=false;
        tempo.setEnabled(tempoAllowed); tempoKey.setEnabled(tempoAllowed);
        tempoKey.display(tempoMode);
        tempo.sync(data.bpm);
        juce::String message;
        if (host) {
            if (clockFlags & StandalonePattern::noTransport) message="Waiting for host transport";
            else if (clockFlags & StandalonePattern::unsupported) message="Host tempo or sample rate out of range";
            else if (running) {
                message = (clockFlags & StandalonePattern::localPhase) ? "Local phase" :
                          (clockFlags & StandalonePattern::barAnchor) ? "4/4 bar" : "PPQ grid";
                message += (clockFlags & StandalonePattern::localTempo) ? "  /  Fallback BPM" : "  /  Host BPM";
            } else message="Host stopped   /   Fallback BPM";
        } else message = model.queued() ? "Return queued for 01   /   Press again to cancel" :
                         tempoMode ? "Turn for BPM   /   Push to finish" :
                         octave ? "Turn for octaves   /   Push for semitones" : "Turn for semitones   /   Push for octaves";
        if (!isEnabled()) message = "External MIDI   /   Pattern paused";
        status.setText(message,juce::dontSendNotification);
        for (size_t i=0; i<steps.size(); ++i) {
            const auto& s=data.steps[i];
            steps[i].setToggleState(i==selected,juce::dontSendNotification);
            steps[i].display(s.gate,running && current==static_cast<int>(i),
                             s.gate?noteName(s.note):juce::String("-"),s.gate && s.slide);
        }
        const auto& step=data.steps[selected];
        pitch.display(step.gate?step.note:1);
        slide.setToggleState(step.slide,juce::dontSendNotification);
        slide.setEnabled(step.gate);
        gate.display(step.gate);
        mark.display(model.marked.load());
        recall.setEnabled(model.marked.load());
        recall.display(model.queued());
        const int bpm=host && !fallback && !tempoMode ? model.hostBpmTenths.load() : data.bpm*10;
        juce::String top=isEnabled() ? (host ? (running?"HOST >":"HOST") : (running?"PLAY":"STOP")) : "MIDI";
        const auto rate=juce::String(bpm/10.0,bpm%10 ? 1:0)+" BPM";
        auto row=number(selected)+"  "+(step.gate?noteName(step.note)+(step.slide?" >":""):"REST");
        if (tempoMode) row = juce::String(data.bpm)+" BPM";
        juce::String base = tempoMode ? "PUSH TO FINISH" : octave ? "OCT   PITCH" : "SEMI  PITCH";
        if (!step.gate && !tempoMode) base+="  "+noteName(step.note);
        if (model.queued()) base="RETURN  >  01";
        if (juce::Time::getMillisecondCounterHiRes()<hintUntil) base=hint;
        if (top!=displayTop || rate!=displayRate || row!=displayRow || base!=displayBase) {
            displayTop=top; displayRate=rate; displayRow=row; displayBase=base; repaintScreen();
        }
    }

    void finishEntry() { tempo.hideTextBox(false); }
    void paint(juce::Graphics& g) override {
        using namespace panel;
        g.addTransform(juce::AffineTransform::scale((float)getWidth()/width));
        g.setColour(Ink(0xff101312)); g.fillRoundedRectangle(screen,8);
        g.setColour(Ink(0xff202d27)); g.fillRoundedRectangle(screen.reduced(7),4);
        g.setColour(Ink(0xff586c61)); g.drawRoundedRectangle(screen.reduced(7),4,1);
        text(g,displayTop,{634,40,76,21},16,phosphor,true,juce::Justification::centredLeft);
        text(g,displayRate,{710,40,95,21},16,phosphor,true,juce::Justification::centredRight);
        g.setColour(Ink(0xff8cbfa1)); g.drawHorizontalLine(64,634,805);
        text(g,displayRow,{633,65,175,40},31,phosphor,true,juce::Justification::centredLeft);
        text(g,displayBase,{634,102,175,23},17,phosphor,true,juce::Justification::centredLeft);
        text(g,"NOTE",{51,442,44,32},15,quiet,true);
        text(g,"BPM",{201,442,36,32},15,quiet,true);
        text(g,"SOURCE",{600,442,68,32},15,quiet,true);
        text(g,"CH",{796,442,28,32},15,quiet,true);
        g.setColour(orange); g.fillRoundedRectangle(826,485,16,12,2);
        text(g,"GATE",{845,479,49,24},15,quiet,true);
        g.setColour(cream); g.drawArrow({930,491,948,491},2,9,6);
        text(g,"SLIDE",{950,479,62,24},15,quiet,true);
        led(g,{1043,489,22,4},true,cue);
        text(g,"PLAYHEAD",{1072,479,78,24},15,quiet,true);
    }
    void resized() override {
        using namespace panel;
        auto place = [&](juce::Component& c, Rect r) { c.setBounds(scaled(*this,r)); };
        place(encoder,{850,27,108,125});
        place(play,{56,368,156,68}); place(stop,{56,368,156,68}); place(hostKey,{56,368,156,68});
        place(tempoKey,{242,368,156,68}); place(gate,{428,368,156,68});
        place(slide,{614,368,156,68}); place(mark,{800,368,156,68}); place(recall,{986,368,156,68});
        place(pitch,{105,443,82,30}); place(tempo,{245,443,114,30}); place(reset,{384,442,90,32});
        place(status,{49,477,593,28});
        status.setFont(font(16.f*getWidth()/width));
        tempo.setTextBoxStyle(juce::Slider::TextBoxLeft,false,tempo.getWidth()*46/100,tempo.getHeight());
        for (int i=0; i<16; ++i) place(steps[static_cast<size_t>(i)],
            {50.f+(i/4)*280.f+(i%4)*66.f,528,62,93});
    }
private:
    bool isRunning() const {
        return host ? (model.hostClock.load() & StandalonePattern::running)!=0 : (model.transport.load()&1u)!=0;
    }
    void repaintScreen() { repaint(panel::scaled(*this,screen)); }
    static juce::String noteName(int n) { return juce::MidiMessage::getMidiNoteName(n,true,true,4); }
    static juce::String number(size_t i) { return juce::String(static_cast<int>(i+1)).paddedLeft('0',2); }
    StandalonePattern& model;
    bool host;
    bool octave=false, tempoMode=false;
    size_t selected=0;
    unsigned lastLoad=0;
    double hintUntil=0;
    const panel::Rect screen{617,27,205,111};
    juce::String hint,displayTop,displayRate,displayRow,displayBase;
    panel::Key play{"PLAY"}, stop{"STOP"}, hostKey{"HOST"}, tempoKey{"TEMPO"}, gate{"GATE"},
               mark{"MARK"}, recall{"RETURN"};
    panel::SmallKey reset;
    panel::Slide slide;
    Encoder encoder;
    juce::Label status;
    Tempo tempo;
    Choice pitch;
    std::array<panel::Key,16> steps;
};
}
