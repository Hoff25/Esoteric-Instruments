// SPDX-License-Identifier: AGPL-3.0-only
// Windowless test of the actual menu items copied by JUCE ComboBox::showPopup.
namespace choices {
using Menu=juce::PopupMenu;
void trigger(Menu& popup,int id) {
    for (Menu::MenuItemIterator it(popup,true);it.next();) {
        auto& item=it.getItem();
        if (item.itemID!=id) continue;
        check(item.isEnabled,"Disabled menu item");
        check(item.customCallback!=nullptr,"Missing item callback");
        check(!item.customCallback->menuItemTriggered(),"Consumed choice must not be replayed by JUCE");
        return;
    }
    throw std::runtime_error("Missing menu item");
}

enum Action { repeat, other, cancel, arrow, late, superseded, quiet };
void exercise(edge::Check& test,bool host,const juce::String& id,bool downbeat,bool tick,Action action) {
    const bool pitch=id=="pitch", source=id=="source";
    auto file=edge::preset(true);
    if (source) {
        live::Rig incoming(host);
        set(*incoming.p,"source",1);
        file=incoming.save();
    }
    live::Rig rig(host);
    auto& box=pitch?control<juce::ComboBox>(*rig.panel,id):control<juce::ComboBox>(*rig.editor,id);
    auto read=[&] {
        if (pitch) {
            const auto step=rig.read().steps[0];
            return step.gate?step.note:1;
        }
        return juce::roundToInt(rig.param(id.toRawUTF8()))+(source?1:0);
    };
    if (downbeat) {
        rig.key("mark");
        control<juce::ComboBox>(*rig.panel,"pitch").setSelectedId(36,juce::sendNotificationSync);
        rig.start(); rig.block(257); rig.key("return");
        rig.block(live::bar-257);
        check(rig.read().steps[0].note==36,"Premature recall");
    }
    const int old=box.getSelectedId();
    auto popup=*box.getRootMenu();
    if (downbeat) {
        rig.block(1);
        check(rig.read().steps[0].note==33,"Missing downbeat recall");
    } else rig.load(file);
    const int restored=read();
    check(restored==(downbeat?(pitch?33:1):(pitch?36:source?2:7)),"Unexpected restored state");
    auto refresh=[&] { control<juce::ComboBox>(*rig.editor,"channel").onChange(); };
    if (tick) {
        refresh();
        popup=*box.getRootMenu();
    }
    const int shown=box.getSelectedId();
    check(box.isEnabled() && shown==(tick?restored:old),"Unexpected menu precondition");
    const int changed=pitch?42:source?3-restored:13;
    const auto* name=action==repeat?"repeat":action==other?"other":action==cancel?"cancel":
                     action==arrow?"arrow":action==late?"late":action==superseded?"replaced":"quiet";
    int wanted=restored;
    bool accessible=true;
    if (action==late) {
        rig.editor.reset();
        trigger(popup,changed);
    } else if (action==arrow) {
        const int offset=source && restored==2?-1:1;
        wanted=restored+offset;
        check(box.keyPressed(juce::KeyPress(offset>0?juce::KeyPress::downKey:juce::KeyPress::upKey)),
              "Selector ignored arrow");
    } else if (action==cancel) {
        // A dismissed popup supplies no item. Delayed notifications are display-only.
        box.hidePopup();
        box.onChange();
    } else {
        const int result=action==repeat?old:action==quiet?restored:changed;
        trigger(popup,result);
        wanted=result;
        if (action==superseded) {
            if (source && wanted==2) rig.load(edge::preset(false));
            else rig.load(file);
            box.onChange();
            wanted=pitch?36:source?3-wanted:7;
        }
    }
    if (rig.editor) {
        // No native peer exists, so ask the actual ComboBox factory directly.
        auto a=box.createAccessibilityHandler();
        accessible=a && a->getActions().contains(juce::AccessibilityActionType::showMenu)
                     && a->getActions().contains(juce::AccessibilityActionType::press)
                     && a->getValueInterface() && a->getValueInterface()->isReadOnly()
                     && a->getValueInterface()->getCurrentValueAsString()==box.getText()
                     && box.getSelectedId()==wanted;
    }
    const int immediate=read();
    rig.editor.reset();
    const int closed=read();
    auto saved=rig.save();
    rig.load(saved); rig.open();
    const int reopened=read();
    test(immediate==wanted && closed==wanted && reopened==wanted && accessible,
         juce::String(host?"host ":"standalone ")+id+(downbeat?" Return ":" load ")+(tick?"refreshed ":"early ")
         +name+" shown="+juce::String(shown)+" expected="+juce::String(wanted)+" immediate="+juce::String(immediate)+
         " closed="+juce::String(closed)+" reopened="+juce::String(reopened)+" accessible="+juce::String(int(accessible)));
}
void allItems(edge::Check& test,bool host) {
    live::Rig rig(host);
    auto& pitch=control<juce::ComboBox>(*rig.panel,"pitch");
    const juce::String prefix=host?"host ":"standalone ";
    for (const juce::String id:{"pitch","channel","source"}) {
        auto& box=id=="pitch"?pitch:control<juce::ComboBox>(*rig.editor,id);
        auto popup=*box.getRootMenu();
        check(box.getNumItems()==(id=="pitch"?50:id=="channel"?16:2),"Incomplete selector");
        for (int i=0;i<box.getNumItems();++i) {
            const int item=box.getItemId(i);
            trigger(popup,item);
            auto step=rig.read().steps[0];
            const int actual=id=="pitch"?(step.gate?step.note:1):
                juce::roundToInt(rig.param(id.toRawUTF8()))+(id=="source"?1:0);
            test(actual==item && box.getSelectedId()==item,prefix+id+" item "+juce::String(item));
        }
    }
}
void obsolete(edge::Check& test,bool host) {
    live::Rig rig(host);
    rig.key("mark"); rig.start(); rig.block(257); rig.key("return");
    rig.block(live::bar-257);
    auto& pitch=control<juce::ComboBox>(*rig.panel,"pitch");
    auto popup=*pitch.getRootMenu();
    trigger(popup,42);
    check(rig.read().steps[0].note==42,"Pre-downbeat choice failed");
    rig.block(1);
    pitch.onChange();
    test(rig.read().steps[0].note==33 && pitch.getSelectedId()==33,
         juce::String(host?"host ":"standalone ")+"pending notification cannot undo Return");
}
}
void runChoices() {
    edge::Check test;
    for (bool host:{false,true}) {
        choices::allItems(test,host);
        choices::obsolete(test,host);
        for (auto id:{"pitch","channel","source"})
            for (bool downbeat:{false,true})
                for (bool tick:{false,true})
                    for (auto action:{choices::repeat,choices::other,choices::cancel,choices::arrow,
                                      choices::late,choices::superseded,choices::quiet})
                        choices::exercise(test,host,id,downbeat,tick,action);
    }
    std::cout<<"Menu choices passed="<<test.passed<<" failed="<<test.failed<<std::endl;
    check(test.failed==0,"Menu selection mismatch");
}
