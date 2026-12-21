// SPDX-License-Identifier: AGPL-3.0-only
// Included by AcidAdapterTests.cpp to exercise the actual shared editor.
namespace live {
using Pattern = ei::acid::Pattern;
using Controls = ei::acid::Controls;
constexpr int stepLength=4800, bar=16*stepLength;
const char* tones[]={"cutoffHz","resonanceQ","envOct","decayMs","level"};

Pattern groove() {
    Pattern pattern;
    pattern.bpm=150;
    const int notes[]={33,33,33,45,36,33,40,33,36,36,33,40,33,36,36,31};
    for (size_t i=0;i<16;++i)
        pattern.steps[i]={notes[i], i!=1 && i!=5 && i!=7 && i!=9 && i!=14, i==2 || i==10};
    return pattern;
}
struct Rig {
    PatternHead head;
    std::unique_ptr<Processor> p;
    EditorPtr editor;
    ei::app::PatternPanel* panel=nullptr;
    bool host;
    int position=0;
    explicit Rig(bool useHost) : host(useHost) {
        Processor::setTypeOfNextNewPlugin(host?Processor::wrapperType_VST3:Processor::wrapperType_Standalone);
        p=processor(2);
        Processor::setTypeOfNextNewPlugin(Processor::wrapperType_Undefined);
        if (host) p->setPlayHead(&head);
        const float settings[]={240,1.45f,1.3f,155,0.28f};
        for (size_t i=0;i<5;++i) set(*p,tones[i],settings[i]);
        auto binary=save();
        auto xml=Processor::getXmlFromBinary(binary.getData(),(int)binary.getSize());
        xml->deleteAllChildElementsWithTagName("PATTERN");
        xml->addChildElement(ei::app::StandalonePattern::encode(groove()).createXml().release());
        Processor::copyXmlToBinary(*xml,binary);
        load(binary);
        p->prepareToPlay(48000,512);
        open();
    }
    void open() {
        editor.reset(p->createEditorAndMakeActive());
        check(editor!=nullptr,"Editor did not reopen");
        panel=&control<ei::app::PatternPanel>(*editor,"pattern");
    }
    juce::MemoryBlock save() {
        juce::MemoryBlock b; p->getStateInformation(b); return b;
    }
    void load(const juce::MemoryBlock& b) { p->setStateInformation(b.getData(),(int)b.getSize()); }
    Pattern read() {
        auto b=save();
        auto xml=Processor::getXmlFromBinary(b.getData(),(int)b.getSize());
        Pattern result;
        check(ei::app::StandalonePattern::decode(juce::ValueTree::fromXml(*xml->getChildByName("PATTERN")),result),
              "Invalid pattern in updated state");
        return result;
    }
    void key(const juce::String& id) { control<juce::TextButton>(*panel,id).onClick(); }
    void knob(const char* id, float v) { control<juce::Slider>(*editor,id).setValue(v,juce::sendNotificationSync); }
    float param(const char* id) {
        auto& paramRef=parameter(*p,id);
        return paramRef.convertFrom0to1(paramRef.getValue());
    }
    Controls sound() {
        return {param(tones[0]),param(tones[1]),param(tones[2]),param(tones[3]),param(tones[4])};
    }
    void start() { position=0; if (!host) key("play"); }
    void stop() { if (!host) key("stop"); block(1500,false); panel->refresh(); }
    std::vector<float> block(int length,bool playing=true) {
        if (host) {
            juce::AudioPlayHead::PositionInfo pos;
            pos.setTimeInSamples(position);
            pos.setPpqPosition(static_cast<double>(position)/(4*stepLength));
            pos.setBpm(150); pos.setIsPlaying(playing); head.position=pos;
        }
        position+=length;
        return render(*p,length);
    }
    void picture(juce::File path) {
        auto image=editor->createComponentSnapshot(editor->getLocalBounds());
        auto stream=path.createOutputStream();
        check(stream && stream->setPosition(0) && stream->truncate().wasOk()
              && juce::PNGImageFormat().writeImageToStream(image,*stream),"Panel snapshot failed");
    }
};
void encoderAndRecall(bool host) {
    Rig rig(host);
    auto& e=control<ei::app::Encoder>(*rig.panel,"encoder");
    auto event=[&](int dy) {
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),{47,47.f+dy},
            juce::ModifierKeys::leftButtonModifier,1,0,0,0,0,&e,&e,{}, {47,47},{},1,dy!=0);
    };
    auto drag=[&](int dy) { e.mouseDown(event(0)); e.mouseDrag(event(dy)); e.mouseUp(event(dy)); };
    auto push=[&] { e.mouseDown(event(0)); e.mouseUp(event(0)); };
    auto wheel=[&](float delta) {
        juce::MouseWheelDetails d{}; d.deltaY=delta; e.mouseWheelMove(event(0),d);
    };
    const auto original=rig.save();
    rig.key("step8");
    check(rig.save()==original,"Selection changed saved data");
    drag(-16);
    auto step=rig.read().steps[7];
    check(!step.gate && step.note==35,"Drag must tune the dormant note in semitones");
    wheel(-1); push(); wheel(1);
    check(rig.read().steps[7].note==46,"Octave or single-detent wheel failed");
    drag(8); push(); wheel(-1);
    check(rig.save()==original,"Pitch round trip failed");
    rig.key("mark"); rig.key("gate");
    rig.key("tempo"); drag(40); push();
    check(rig.read().bpm==145,"Tempo encoder failed");
    rig.knob("level",0.17f);
    rig.knob("cutoffHz",1700);
    rig.key("return");
    auto restored=rig.read();
    check(restored.bpm==145 && !restored.steps[7].gate && std::abs(rig.param("level")-0.17f)<0.0001f &&
          std::abs(rig.param("cutoffHz")-240)<0.01f,"Stopped Return changed tempo, output or retained edits");
    rig.load(original); rig.panel->refresh();
    check(!control<juce::TextButton>(*rig.panel,"return").isEnabled(),"Loaded preset retained transient mark");
    rig.start(); rig.block(256); rig.panel->refresh();
    if (host) check(!control<juce::TextButton>(*rig.panel,"tempo").isEnabled(),"HOST tempo not locked");
    rig.key("mark"); rig.key("gate"); rig.knob("cutoffHz",1099); rig.key("return"); rig.key("return");
    rig.block(bar);
    check(rig.read().steps[7].gate && rig.param("cutoffHz")>1098,"Second press failed to cancel");
    rig.key("return"); rig.stop();
    rig.start(); rig.block(bar+256); rig.stop();
    check(rig.read().steps[7].gate && rig.param("cutoffHz")>1098,"Queued recall survived Stop");
    rig.key("return");
    check(rig.save()==original,"Explicit stopped Return after restart failed");
    rig.start(); rig.block(1024);
    rig.key("gate"); rig.knob("cutoffHz",2000); rig.key("return");
    rig.load(original); rig.panel->refresh(); rig.block(bar);
    check(rig.save()==original && !control<juce::TextButton>(*rig.panel,"return").isEnabled(),
          "File restore retained queued mark");
    std::cout<<"PASS "<<(host?"VST3":"standalone")<<" selection, wheel/drag, push octave, BPM, stopped Return, "
             <<"second-press cancel, Stop cancels through restart, preset invalidation\n";
}
void desktopInputs(bool host) {
    Rig rig(host);
    auto binary=rig.save();
    auto& pitch=control<juce::ComboBox>(*rig.panel,"pitch");
    auto& source=control<juce::ComboBox>(*rig.editor,"source");
    auto& channel=control<juce::ComboBox>(*rig.editor,"channel");
    auto& cutoff=control<juce::Slider>(*rig.editor,"cutoffHz");
    auto& label=control<juce::Label>(cutoff,"cutoffHzValue");
    rig.load(binary);
    pitch.setSelectedId(54,juce::sendNotificationSync);
    const bool newPitch=rig.read().steps[0].note==54;
    rig.load(binary);
    channel.setSelectedId(7,juce::sendNotificationSync);
    const bool newChannel=rig.param("channel")==7;
    rig.load(binary);
    source.setSelectedId(2,juce::sendNotificationSync);
    const bool newSource=rig.param("source")==1;
    std::cout<<"Changes after restore and before timer: pitch="<<newPitch
             <<" channel="<<newChannel<<" source="<<newSource<<"\n";
    check(newPitch && newChannel && newSource,"New selection after load lost before timer");
    rig.load(binary); source.onChange(); rig.panel->refresh();
    auto type=[&](const char* s) {
        label.showEditor();
        check(label.getCurrentTextEditor()!=nullptr,"Value box did not open");
        label.getCurrentTextEditor()->setText(s,false);
    };
    type("930"); label.hideEditor(false);
    check(std::abs(rig.param("cutoffHz")-930)<0.01f,"Typed cutoff did not commit");
    type("1460");
    source.setSelectedId(2,juce::sendNotificationAsync);
    channel.setSelectedId(5,juce::sendNotificationAsync);
    pitch.setSelectedId(58,juce::sendNotificationAsync);
    rig.load(binary);
    channel.onChange();
    label.hideEditor(false);
    rig.panel->refresh();
    check(rig.save()==binary,"Stale menu or cutoff replaced loaded values");
    auto& tempo=control<juce::Slider>(*rig.panel,"bpm");
    auto bpmEntry=[&](bool restore) {
        tempo.showTextBox();
        juce::Label* box=nullptr;
        for (auto* child:tempo.getChildren())
            if (auto* l=dynamic_cast<juce::Label*>(child)) box=l;
        check(box && box->getCurrentTextEditor(),"Tempo box failed to open");
        box->getCurrentTextEditor()->setText("181",false);
        if (restore) rig.load(binary);
        tempo.hideTextBox(false);
    };
    bpmEntry(true);
    check(rig.read().bpm==150,"Pending typed tempo overwrote file");
    bpmEntry(false);
    check(rig.read().bpm==181,"New typed tempo after load lost");
    rig.load(binary); rig.panel->refresh();
    rig.key("mark"); rig.start(); rig.block(256); rig.panel->refresh();
    rig.knob("cutoffHz",1700); rig.key("return");
    type("2250"); rig.block(bar); label.hideEditor(false);
    check(rig.save()==binary,"Stale cutoff overwrote the downbeat");
    rig.key("step8"); rig.key("gate"); rig.key("return");
    rig.load(binary);
    source.setSelectedId(2,juce::sendNotificationSync);
    check(rig.param("source")==1,"New source after load lost before timer");
    source.setSelectedId(1,juce::sendNotificationSync);
    rig.start(); rig.block(256); rig.key("mark"); rig.key("gate"); rig.key("return");
    source.setSelectedId(2,juce::sendNotificationSync);
    channel.setSelectedId(16,juce::sendNotificationSync);
    rig.block(2400);
    check(rig.param("source")==1 && rig.param("channel")==16,"Desktop MIDI controls failed");
    check(silent(render(*rig.p,256,{{0,on(66,127,1)}})),"Wrong MIDI channel sounded");
    check(!silent(render(*rig.p,256,{{0,on(66,127,16)}})),"Selected MIDI channel failed");
    source.setSelectedId(1,juce::sendNotificationSync);
    rig.start(); rig.block(bar);
    check(rig.read().steps[7].gate,"Queued Return survived MIDI switch");
    rig.stop();
    std::cout<<"PASS "<<(host?"VST3":"standalone")<<" typed value, load/Return during edits, MIDI channel 16, "
             <<"wrong channel rejection, MIDI cancels queue\n";
}
void audio(bool host,int chunk,juce::File output) {
    Rig rig(host);
    const auto original=rig.save();
    auto score=groove();
    auto controls=rig.sound();
    const auto soundAtMark=controls;
    const bool exporting=output!=juce::File{};
    if (exporting) {
        const auto example=output.getChildFile("Live groove - 150 BPM.filterstate");
        check(example.replaceWithData(original.getData(),original.getSize()),"Preset export failed");
        juce::MemoryBlock fromFile;
        check(example.loadFileAsData(fromFile) && fromFile==original,"Preset readback failed");
        rig.load(fromFile); rig.p->prepareToPlay(48000,chunk); rig.panel->refresh();
        rig.key("step8");
        rig.picture(output.getChildFile("ACID CORE.png"));
        rig.editor->setSize(840,468);
        rig.picture(output.getChildFile("compact.png"));
        rig.editor->setSize(1200,668);
    }
    auto voice=referenceVoice(*rig.p,48000);
    std::vector<float> actual,expected(4*bar);
    auto play=[&](int until) {
        while (rig.position<until) {
            auto part=rig.block(std::min(chunk,until-rig.position));
            actual.insert(actual.end(),part.begin(),part.end());
        }
    };
    rig.start();
    bool held=false;
    for (int step=0;step<64;++step) {
        const int start=step*stepLength;
        if (step==1) {
            play(start); rig.key("mark");
            if (exporting) {
                rig.editor->setSize(840,468);
                rig.picture(output.getChildFile("compact playing.png"));
                rig.editor->setSize(1200,668);
            }
        }
        if (step==17) {
            play(start); rig.key("step8"); rig.key("gate");
            control<juce::ToggleButton>(*rig.panel,"slide").setToggleState(true,juce::sendNotificationSync);
            score.steps[7]={33,true,true};
            auto edit=rig.read().steps[7];
            check(edit.gate && edit.note==33 && edit.slide,"Step 08 must slide from A1");
            // Remove the next attack from the variation. A late Return now drops 01.
            rig.key("step1"); rig.key("gate"); score.steps[0].gate=false;
            rig.key("step8");
        }
        if (step>=17 && step<=24) {
            play(start);
            rig.knob("cutoffHz",240.f*std::pow(9.f,(step-16)/8.f));
            rig.knob("resonanceQ",1.9f);
            rig.knob("envOct",1.85f);
            rig.knob("decayMs",210);
            controls=rig.sound();
            voice.setControls(controls);
        }
        if (step==27) {
            play(start+113);
            rig.key("return");
            if (exporting) rig.picture(output.getChildFile("Return queued.png"));
            if (chunk>bar) rig.editor.reset(); // no timer, listener or UI to re-publish the state
        }
        if (step==32) {
            // Fixed independent schedule. On the exact downbeat the original
            // pattern and all four targets precede step 01. No preset load.
            score=groove();
            voice.setControls(soundAtMark);
        }
        const auto s=score.steps[step%16];
        if (s.gate) voice.noteOn(s.note,1.f,held);
        else if (held) voice.release();
        voice.render(expected.data()+start,stepLength/2);
        held=s.gate && s.slide;
        if (s.gate && !held) voice.release();
        voice.render(expected.data()+start+stepLength/2,stepLength/2);
    }
    play(4*bar);
    auto mismatch=std::mismatch(expected.begin(),expected.end(),actual.begin());
    if (mismatch.first!=expected.end())
        throw std::runtime_error(std::string(host?"VST3":"Standalone")+" first mismatch at "+
            std::to_string(mismatch.first-expected.begin())+" with block "+std::to_string(chunk));
    check(std::any_of(actual.begin()+2*bar,actual.begin()+2*bar+1200,[](float x){ return std::abs(x)>0.001f; }),
          "First recalled attack was silent");
    check(rig.save()==original,"Recalled state differs before UI refresh");
    if (chunk>bar) rig.open();
    rig.stop();
    if (exporting) {
        auto file=output.getChildFile("Mark - A1 slide - Return.wav");
        std::unique_ptr<juce::OutputStream> stream=file.createOutputStream();
        check(stream!=nullptr && stream->setPosition(0),"WAV output unavailable");
        auto writer=juce::WavAudioFormat().createWriterFor(stream,
            juce::AudioFormatWriterOptions{}.withSampleRate(48000).withNumChannels(2).withBitsPerSample(24));
        const float* samples[]={actual.data(),actual.data()};
        check(writer && writer->writeFromFloatArrays(samples,2,(int)actual.size()),"WAV export failed");
    }
    std::cout<<"PASS "<<(host?"VST3":"standalone")<<" block="<<chunk
             <<" all "<<actual.size()<<" stereo frames matched, step 08 edit and slide, recall "
             <<"at frame "<<2*bar<<", first attack, four controls, save before timer"
             <<(chunk>bar?", editor closed":"")<<"\n";
}
}
void runPerformance(juce::File output) {
    for (const bool host : {false,true}) {
        live::encoderAndRecall(host);
        live::desktopInputs(host);
        for (const int block : {64,257,100003})
            live::audio(host,block,(!host && block==257)?output:juce::File{});
    }
}
