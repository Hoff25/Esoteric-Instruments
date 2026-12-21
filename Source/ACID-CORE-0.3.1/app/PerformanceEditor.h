// SPDX-License-Identifier: AGPL-3.0-only
// Included next to Processor so both wrappers use exactly the same controls.
class Pot final : public juce::Slider {
public:
    using Param = juce::RangedAudioParameter;
    void connect(Param& target, ei::app::StandalonePattern& pattern, int index,
                 ei::app::PatternPanel& screen) {
        parameter=&target;
        kind=index;
        setComponentID(target.paramID);
        setName(target.getName(80));
        setTooltip(getName()+"   /   Drag or scroll. Double-click the value to type.");
        setSliderStyle(RotaryHorizontalVerticalDrag);
        setTextBoxStyle(NoTextBox,false,0,0);
        const auto& range=target.getNormalisableRange();
        setRange(range.start,range.end);
        setMouseDragSensitivity(195);
        setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
        value.setComponentID(target.paramID+"Value");
        value.setEditable(false,true,false);
        value.setJustificationType(juce::Justification::centred);
        value.setColour(juce::Label::textColourId,ei::app::panel::quiet);
        value.setColour(juce::Label::textWhenEditingColourId,ei::app::panel::cream);
        value.setColour(juce::Label::backgroundWhenEditingColourId,ei::app::panel::dark);
        addAndMakeVisible(value);
        value.prepareEntry = [this,&pattern] {
            editLoad=pattern.loaded.load();
            editRecall=pattern.recalls.load();
            sync();
        };
        value.onEditorShow = [this] {
            if (auto* field=value.getCurrentTextEditor()) {
                field->setInputRestrictions(10,"0123456789.");
                field->setText(parameter->getText(parameter->getValue(),32),false);
                field->selectAll();
            }
        };
        value.onTextChange = [this,&pattern] {
            const auto number=value.getText().trim().toStdString();
            char* end=nullptr;
            const auto v=std::strtod(number.c_str(),&end);
            if (end!=number.c_str() && *end=='\0' && std::isfinite(v) &&
                editLoad==pattern.loaded.load() && (kind==4 || editRecall==pattern.recalls.load())) {
                // Compare against the actual loaded value even before a UI tick.
                setValue(parameter->convertFrom0to1(parameter->getValue()),juce::dontSendNotification);
                setValue(v,juce::sendNotificationSync);
            }
            sync();
        };
        onDragStart=[this] { parameter->beginChangeGesture(); dragging=true; };
        onDragEnd=[this] { dragging=false; parameter->endChangeGesture(); };
        onValueChange=[this,&screen] {
            if (!dragging) parameter->beginChangeGesture();
            parameter->setValueNotifyingHost(parameter->convertTo0to1(static_cast<float>(getValue())));
            if (!dragging) parameter->endChangeGesture();
            sync();
            screen.flash(juce::String(labels[kind])+" "+value.getText());
        };
        sync();
    }
    double valueToProportionOfLength(double v) override {
        return parameter ? parameter->convertTo0to1(static_cast<float>(v)) : v;
    }
    double proportionOfLengthToValue(double n) override {
        return parameter ? parameter->convertFrom0to1(static_cast<float>(n)) : n;
    }
    void finishEntry() { value.hideEditor(false); }
    void sync() {
        const float n=parameter->getValue();
        setValue(parameter->convertFrom0to1(n),juce::dontSendNotification);
        if (!value.isBeingEdited()) value.setText(parameter->getText(n,32)+units[kind],juce::dontSendNotification);
    }
    void resized() override {
        juce::Slider::resized();
        const float s=getWidth()/180.f;
        value.setBounds(juce::roundToInt(38*s),getHeight()-juce::roundToInt(22*s),
                        juce::roundToInt(104*s),juce::roundToInt(22*s));
        value.setFont(ei::app::panel::font(16.5f*s,true));
    }
    void paint(juce::Graphics& g) override {
        using namespace ei::app::panel;
        const float s=getWidth()/180.f;
        g.addTransform(juce::AffineTransform::scale(s));
        const auto normalized=static_cast<float>(valueToProportionOfLength(getValue()));
        rotary(g,90,kind==4 ? 47.f : 67.f,kind==0 ? 50.f : (kind==4 ? 31.f : 42.f),
               normalized,kind==0,false,isMouseOver() || hasKeyboardFocus(false));
        text(g,labels[kind],{0,getHeight()/s-42,180,22},kind==4?15.f:17.f,
             kind==0 ? orange:cream);
    }
private:
    Param* parameter=nullptr;
    unsigned editLoad=0,editRecall=0;
    int kind=0;
    bool dragging=false;
    ei::app::EntryLabel value;
    inline static const char* labels[]={"CUTOFF","RESO","ENV AMT","DECAY","OUTPUT"};
    inline static const char* units[]={" Hz"," Q"," oct"," ms",""};
};

struct PanelTheme final : juce::LookAndFeel_V4 {
    juce::Label* createSliderTextBox(juce::Slider& slider) override {
        std::unique_ptr<juce::Label> standard(juce::LookAndFeel_V4::createSliderTextBox(slider));
        auto* bpm=dynamic_cast<ei::app::Tempo*>(&slider);
        if (!bpm) return standard.release();
        auto box=std::make_unique<ei::app::EntryLabel>();
        standard->copyAllExplicitColoursTo(*box);
        box->setJustificationType(juce::Justification::centred);
        box->setKeyboardType(juce::TextInputTarget::numericKeyboard);
        box->prepareEntry=[bpm] { bpm->prepareEntry(); };
        return box.release();
    }

    void positionComboBoxText(juce::ComboBox& menu,juce::Label& label) override {
        const auto h=menu.getHeight();
        label.setBorderSize(juce::BorderSize<int>{});
        label.setBounds(2,0,menu.getWidth()-h*3/4,h);
        label.setJustificationType(juce::Justification::centred);
        label.setFont(ei::app::panel::font(h*0.57f,true));
    }
    void drawComboBox(juce::Graphics& g,int w,int h,bool,int,int,int,int,juce::ComboBox& menu) override {
        using namespace ei::app::panel;
        auto bounds=menu.getLocalBounds().toFloat().reduced(0.5f);
        g.setColour(dark); g.fillRoundedRectangle(bounds,4);
        g.setColour(menu.hasKeyboardFocus(false) ? orange:line); g.drawRoundedRectangle(bounds,4,1);
        g.setColour(quiet);
        g.drawLine(w-h*0.58f,h*0.42f,w-h*0.38f,h*0.59f,1.5f);
        g.drawLine(w-h*0.38f,h*0.59f,w-h*0.18f,h*0.42f,1.5f);
    }
};

class Editor final : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit Editor(Processor& p)
        : AudioProcessorEditor(p), processor(p),
          sequencer(p.pattern,p.wrapperType==juce::AudioProcessor::wrapperType_VST3) {
        using namespace ei::app::panel;
        setOpaque(true);
        theme.setColour(juce::ComboBox::backgroundColourId,dark);
        theme.setColour(juce::ComboBox::outlineColourId,line);
        theme.setColour(juce::ComboBox::textColourId,cream);
        theme.setColour(juce::ComboBox::arrowColourId,quiet);
        theme.setColour(juce::PopupMenu::backgroundColourId,dark);
        theme.setColour(juce::PopupMenu::textColourId,cream);
        theme.setColour(juce::PopupMenu::highlightedBackgroundColourId,orange);
        theme.setColour(juce::PopupMenu::highlightedTextColourId,dark);
        theme.setColour(juce::TextButton::buttonColourId,dark);
        theme.setColour(juce::Slider::textBoxOutlineColourId,line);
        theme.setColour(juce::Slider::textBoxBackgroundColourId,dark);
        theme.setColour(juce::Slider::textBoxTextColourId,cream);
        theme.setColour(juce::TextEditor::backgroundColourId,dark);
        theme.setColour(juce::TextEditor::textColourId,cream);
        theme.setColour(juce::TextEditor::highlightColourId,orange.darker());
        theme.setColour(juce::TextEditor::focusedOutlineColourId,orange);
        setLookAndFeel(&theme);
        addAndMakeVisible(sequencer);
        auto& state=p.parametersForEditor();
        const char* ids[]={"cutoffHz","resonanceQ","envOct","decayMs","level"};
        for (size_t i=0;i<knobs.size();++i) {
            knobs[i].connect(*state.getParameter(ids[i]),p.pattern,static_cast<int>(i),sequencer);
            addAndMakeVisible(knobs[i]);
        }
        auto connect=[&](ei::app::Choice& menu,const char* id,int shift) {
            menu.bind([param=state.getParameter(id),shift](int selected) {
                param->beginChangeGesture();
                param->setValueNotifyingHost(param->convertTo0to1(static_cast<float>(selected-shift)));
                param->endChangeGesture();
            });
        };
        connect(source,"source",1);
        connect(channel,"channel",0);
        source.setComponentID("source");
        source.addItem(p.hasPatternPanel()?"Panel":"Audition",1); source.addItem("MIDI",2);
        channel.setComponentID("channel");
        for (int i=1;i<=16;++i) channel.addItem(juce::String(i),i);
        addAndMakeVisible(source); addAndMakeVisible(channel);
        source.onChange=channel.onChange=[this] { timerCallback(); };
        const char* labels[]={"Hold C2","Hold Eb2","Hold F2"};
        const int notes[]={36,39,41};
        for (size_t i=0;i<keys.size();++i) {
            auto& key=keys[i];
            key.setButtonText(labels[i]);
            key.onStateChange=[this,i,note=notes[i]] {
                if (keys[i].isDown() && processor.auditionEnabled()) processor.audition.store(note);
                else { int expected=note; processor.audition.compare_exchange_strong(expected,-1); }
            };
            addAndMakeVisible(key);
        }
        seenEdits=p.pattern.edits.load();
        timerCallback();
        startTimerHz(30);
        setResizable(true,true);
        setResizeLimits(840,468,2100,1169);
        if (auto* limits=getConstrainer()) limits->setFixedAspectRatio((double)width/height);
        setSize(width,height);
    }
    ~Editor() override {
        stopTimer();
        processor.audition.store(-1);
        sequencer.finishEntry();
        for (auto& k:knobs) k.finishEntry();
        publishEdits();
        setLookAndFeel(nullptr);
    }
    void paint(juce::Graphics& g) override {
        g.fillAll(ei::app::panel::dark);
        g.addTransform(juce::AffineTransform::scale((float)getWidth()/ei::app::panel::width));
        ei::app::panel::faceplate(g);
    }
    void resized() override {
        using namespace ei::app::panel;
        sequencer.setBounds(getLocalBounds());
        for (int i=0;i<4;++i)
            knobs[(size_t)i].setBounds(scaled(*this,{90.f+280*i,165,180,176}));
        knobs[4].setBounds(scaled(*this,{986,23,180,136}));
        source.setBounds(scaled(*this,{674,443,105,30}));
        channel.setBounds(scaled(*this,{833,443,58,30}));
        for (int i=0;i<3;++i)
            keys[(size_t)i].setBounds(scaled(*this,{903.f+82*i,442,80,32}));
    }
private:
    void publishEdits() {
        processor.pattern.flushToneChanges();
        const auto edits=processor.pattern.edits.load();
        if (edits!=seenEdits && processor.wrapperType==juce::AudioProcessor::wrapperType_VST3)
            processor.updateHostDisplay(juce::AudioProcessor::ChangeDetails{}.withNonParameterStateChanged(true));
        seenEdits=edits;
    }
    void timerCallback() override {
        auto sync=[&](ei::app::Choice& menu,int shift) {
            auto* p=processor.parametersForEditor().getParameter(menu.getComponentID());
            menu.display(juce::roundToInt(p->convertFrom0to1(p->getValue()))+shift);
        };
        sync(source,1); sync(channel,0);
        for (auto& key:keys) key.setEnabled(processor.auditionEnabled());
        sequencer.setEnabled(processor.panelEnabled() && processor.hasPatternPanel());
        sequencer.refresh();
        for (auto& k:knobs) k.sync();
        publishEdits();
    }
    Processor& processor;
    PanelTheme theme;
    ei::app::PatternPanel sequencer;
    std::array<Pot,5> knobs;
    std::array<ei::app::panel::SmallKey,3> keys;
    ei::app::Choice source,channel;
    unsigned seenEdits=0;
};
