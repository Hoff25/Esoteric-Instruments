// SPDX-License-Identifier: AGPL-3.0-only
// In-process editor lifecycle checks. Use both same-value and changed restores.
namespace edge {
juce::MemoryBlock preset(bool changed) {
    live::Rig rig(false);
    if (changed) {
        control<juce::Slider>(*rig.panel,"bpm").setValue(120,juce::sendNotificationSync);
        control<juce::ComboBox>(*rig.panel,"pitch").setSelectedId(36,juce::sendNotificationSync);
        set(*rig.p,"channel",7);
    }
    return rig.save();
}

struct Check {
    int passed=0, failed=0;
    void operator()(bool ok,const juce::String& name) {
        if (ok) ++passed; else ++failed;
        std::cout<<(ok?"PASS ":"FAIL ")<<name<<std::endl;
    }
};

void entry(Check& test,bool host,bool changed,bool stale) {
    const auto file=preset(changed);
    const auto prefix=juce::String(host?"host ":"standalone ")+(changed?"changed ":"same ")+(stale?"stale ":"fresh ");
    for (const juce::String id:{"pitch","source","channel"}) {
        live::Rig rig(host);
        auto& menu=id=="pitch"?control<juce::ComboBox>(*rig.panel,id):control<juce::ComboBox>(*rig.editor,id);
        const int chosen=id=="pitch"?55:id=="channel"?13:2;
        const int loaded=id=="pitch"?(changed?36:33):id=="channel"?(changed?7:1):1;
        const int expected=stale?loaded:chosen;
        auto inspect=[&] {
            auto state=rig.save();
            auto xml=Processor::getXmlFromBinary(state.getData(),(int)state.getSize());
            if (id=="pitch") return xml->getChildByName("PATTERN")->getChildElement(0)->getIntAttribute("note");
            return xml->getChildByAttribute("id",id)->getIntAttribute("value")+(id=="source"?1:0);
        };
        if (stale) menu.setSelectedId(chosen,juce::sendNotificationAsync);
        rig.load(file);
        if (!stale) menu.setSelectedId(chosen,juce::sendNotificationAsync);
        const int saved=inspect();
        rig.editor.reset();
        const int closed=inspect();
        const auto persisted=rig.save();
        rig.load(persisted); rig.open();
        const auto fromDisk=inspect();
        test(saved==expected,prefix+id+" immediate save="+juce::String(saved));
        test(closed==expected && fromDisk==expected,prefix+id+" close/reopen="+juce::String(fromDisk));
    }
    for (int path=0;path<4;++path) {
        live::Rig rig(host);
        auto& tempo=control<juce::Slider>(*rig.panel,"bpm");
        auto type=[&] {
            tempo.showTextBox();
            for (auto* child:tempo.getChildren()) if (auto* label=dynamic_cast<juce::Label*>(child))
                if (auto* field=label->getCurrentTextEditor()) { field->setText(path==3?"150":"211",false); return; }
            throw std::runtime_error("Missing tempo text editor");
        };
        if (stale) type();
        rig.load(file);
        if (!stale) type();
        if (path!=0) { rig.panel->refresh(); rig.panel->refresh(); }
        if (path!=2) tempo.hideTextBox(false);
        rig.editor.reset(); auto state=rig.save(); rig.load(state); rig.open();
        const int bpm=rig.read().bpm;
        test(bpm==(stale?(changed?120:150):(path==3?150:211)),prefix+"tempo "+
             (path==0?"commit":path==1?"refresh":path==2?"close":"retype prior value")+"="+juce::String(bpm));
    }
    for (auto id:live::tones) {
        live::Rig rig(host);
        auto& pot=control<juce::Slider>(*rig.editor,id);
        auto& value=control<juce::Label>(pot,juce::String(id)+"Value");
        const auto initial=rig.param(id);
        const auto target=juce::String(id)=="level"?0.21f:initial*1.1f;
        auto type=[&] {
            value.showEditor();
            check(value.getCurrentTextEditor()!=nullptr,"Pot editor missing");
            value.getCurrentTextEditor()->setText(juce::String(target,4),false);
        };
        if (stale) type();
        rig.load(file);
        if (!stale) type();
        rig.editor.reset(); auto state=rig.save(); rig.load(state); rig.open();
        test(std::abs(rig.param(id)-(stale?initial:target))<0.005f,prefix+id+" typed close="+juce::String(rig.param(id)));
    }
    if (changed && !stale) {
        live::Rig rig(host);
        auto& pot=control<juce::Slider>(*rig.editor,"level");
        auto& value=control<juce::Label>(pot,"levelValue");
        const auto shown=value.getText();
        live::Rig other(host);
        other.knob("level",0.14f);
        rig.load(other.save());
        value.showEditor();
        check(value.getCurrentTextEditor()!=nullptr,"Output editor missing");
        value.getCurrentTextEditor()->setText(shown,false);
        value.hideEditor(false);
        test(std::abs(rig.param("level")-0.28f)<0.0001f,prefix+"output retype prior value="+juce::String(rig.param("level")));
    }
}

void emptyHost(Check& test) {
    for (bool stop:{false,true}) {
        live::Rig rig(true);
        rig.start();rig.block(197);rig.key("mark");
        rig.key("step8");rig.key("gate");rig.knob("cutoffHz",1900);
        rig.key("step1");rig.key("gate");rig.key("return");
        rig.block(0,!stop);
        rig.panel->refresh();
        test(rig.read().steps[7].gate && !rig.read().steps[0].gate && rig.param("cutoffHz")>1800,
             juce::String("no manufactured step on empty ")+(stop?"Stop":"Play"));
        if (stop) rig.start();
        else rig.block(live::bar-197);
        auto first=rig.block(257);
        test(rig.read().steps[7].gate==stop && rig.read().steps[0].gate!=stop &&
             ((rig.param("cutoffHz")>1800)==stop),stop?"empty Stop cancels Return":"empty Play leaves Return queued");
        if (!stop) test(!silent(first),"empty Play preserves expected attack");
    }
}
}
void runEdges() {
    edge::Check test;
    for (bool host:{false,true})
        for (bool changed:{false,true})
            for (bool stale:{false,true})
                edge::entry(test,host,changed,stale);
    edge::emptyHost(test);
    std::cout<<"Editor lifecycle passed="<<test.passed<<" failed="<<test.failed<<std::endl;
    check(test.failed==0,"Editor lifecycle mismatch");
}
