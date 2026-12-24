#pragma once
#include "Station.h"
namespace stamp {
void Station::replace(int which,const Array<File>& list){
    if(which<0||list.isEmpty()||which+list.size()>rows){say("Drop the files higher up so each WAV gets a row.");return;}
    try{
        Kit next=kit;
        for(int i=0;i<list.size();++i)next.lane[which+i].replace(readShot(list[i]));
        remember();kit=std::move(next);row=which;player.pad.offer();changed();
        if(!playing&&list.size()==1)audition(which,false,false);
        say(String(list.size())+" sample(s) loaded. Existing steps kept.");
    }catch(const std::exception& e){say(e.what());}
}
void Station::session(const File& f){
    try{
        auto next=openSession(f,bankDir);
        stop();remember();kit=std::move(next);page=row=0;document=f.getFileNameWithoutExtension();
        changed();dirty=false;say("Opened "+document+". Playback stopped.");
    }catch(const std::exception& e){say(e.what());}
}
void Station::importTiming(int which,const File& source){
    try{
        Kit next=kit;
        int n=lift(next,which,readShot(source,true));
        remember();kit=std::move(next);row=which;changed();
        say("Row "+String(row+1)+" now uses "+String(n)+" detected steps. BPM kept. Ctrl+Z restores the row.");
    }catch(const std::exception& e){say(e.what());}
}
void Station::filesDropped(const StringArray& paths,int x,int y){
    drop=-1;finishNumber(true);if(paths.isEmpty())return;
    if(paths.size()==1&&File(paths[0]).hasFileExtension("ritualist;stamp")){session(File(paths[0]));return;}
    if(at({x,y})=="lift"){
        if(paths.size()!=1){say("Drop one WAV to borrow its timing.");return;}
        importTiming(row,File(paths[0]));return;
    }
    Array<File> list;for(auto& path:paths)list.add(File(path));
    int r=whichRow(y);replace(r<0?row:r,list);
}
void Station::choose(int what,bool closeAfter){
    const String title[]={"Choose a WAV of up to 8 seconds","Open pattern","Save pattern with sample links","Export 48 kHz stereo loop","Extract timing from a WAV loop into the selected row"};
    File start;
    bool saving=what==2||what==3;
    if(saving){
        auto name=what==2?(document+".ritualist"):loopName(kit)+".wav";
        start=File::getSpecialLocation(File::userDocumentsDirectory).getChildFile(name);
    }
    picker=std::make_unique<FileChooser>(title[what],start,what==1?"*.ritualist;*.stamp":what==2?"*.ritualist":"*.wav");
    int flags=FileBrowserComponent::canSelectFiles|(saving?FileBrowserComponent::saveMode|
        FileBrowserComponent::warnAboutOverwriting:FileBrowserComponent::openMode);
    picker->launchAsync(flags,[s=SafePointer<Station>(this),what,which=row,closeAfter](const FileChooser& box){
        File f=box.getResult();if(!s||f==File{})return;
        if(!what){s->replace(which,{f});return;}
        if(what==1){s->session(f);return;}
        if(what==4){s->importTiming(which,f);return;}
        auto dest=f.withFileExtension(what==2?"ritualist":"wav");
        if(dest!=f&&dest.existsAsFile()){s->say("File exists. Select it directly to confirm overwrite.");return;}
        try{
            if(what==2){
                saveSession(s->kit,dest,s->bankDir);s->dirty=false;s->document=dest.getFileNameWithoutExtension();
                s->say("Saved "+dest.getFileName()+". Keep source WAVs in place.");
                if(closeAfter)JUCEApplication::quit();
            }else{
                if(s->ready!=s->revision)s->renderNow();
                writeLoop(s->kit,s->rendered,dest);
                s->say("Saved "+dest.getFileName()+". Drop it on A with 1/16 at "+String(s->kit.bpm)+" BPM.");
            }
        }catch(const std::exception& e){s->say(e.what());}
    });
}
void Station::menu(int which){
    row=which;repaint();
    PopupMenu m;
    m.addItem(1,"Load WAV...");
    m.addItem(2,"Hear this pad",bool(kit.lane[row].sample));
    if(!bank.isEmpty())m.addSectionHeader("SAMPLE BANK");
    int pos=0;
    for(auto& f:bank){
        if(pos&&pos%17==0)m.addColumnBreak();
        m.addItem(100+pos,f.getFileNameWithoutExtension(),true,pathOf(kit.lane[row].sample)==f);++pos;
    }
    m.showMenuAsync(PopupMenu::Options().withTargetComponent(this).withMousePosition(),[s=SafePointer<Station>(this),which](int id){
        if(!s||!id)return;
        if(id==1)s->choose(0);
        else if(id==2)s->audition(which,false,false);
        else if(id>=100&&id-100<s->bank.size())s->replace(which,{s->bank[id-100]});
    });
}
void Station::deviceMenu(){
    auto devices=player.devices();
    if(devices.isEmpty()){say("No stereo output available. You can still edit and export.");return;}
    PopupMenu m;m.addSectionHeader("STEREO OUTPUT");
    for(int i=0;i<devices.size();i++)m.addItem(i+1,devices[i],true,devices[i]==player.name);
    m.showMenuAsync(PopupMenu::Options().withTargetComponent(this).withMousePosition(),[s=SafePointer<Station>(this),devices](int id){
        if(!s||!id)return;
        s->stop();s->player.open(devices[id-1]);if(!s->player.online)s->say(s->player.error);
    });
}
File Station::prepareDrag(bool hit){
        File path;
        if(!hit&&lastSent==revision&&sent.existsAsFile())path=sent;
        else{
            if(!hit&&ready!=revision)renderNow();
            auto& lane=kit.lane[row];
            if(hit&&!lane.sample){throw std::runtime_error("Load a WAV on this row first.");}
            if(!hit&&!canSend()){throw std::runtime_error("Paint at least one audible hit before dragging.");}
            auto label=hit?"Ritualist_pad_"+String(row+1):loopName(kit);
            auto scratch=File::getSpecialLocation(File::tempDirectory);
            path=scratch.getChildFile(label+"_"+Uuid().toString()+".wav");
            auto copy=std::make_unique<TemporaryFile>(File{},path);
            if(hit)slicer::write(path,prepare(lane));
            else writeLoop(kit,rendered,path);
            transfers.push_back(std::move(copy));
            if(!hit){sent=path;lastSent=revision;}
        }
        return path;
}
void Station::transfer(bool hit){
    try{
        auto path=prepareDrag(hit);
        // Slicer loads asynchronously. Keep the temporary WAV alive after mouse-up.
        auto ok=DragAndDropContainer::performExternalDragDropOfFiles({path.getFullPathName()},false,this);
        if(!ok)say("Drag unavailable. Use Export WAV and drop the saved file on Slicer.");
        else say(hit?"Drop the hit on B and choose One hit.":"Drop on A. Use 1/16 at "+String(kit.bpm)+" BPM.");
    }catch(const std::exception& e){say(e.what());}
}
bool numeric(const String& id){return id=="bpm"||id=="db"||id=="pitch"||id=="start"||id=="length"||id=="volume";}
int Station::value(const String& id)const{
    const auto& t=kit.lane[row];
    if(id=="bpm")return kit.bpm;
    if(id=="db")return t.db;
    if(id=="pitch")return t.pitch;
    if(id=="start")return t.start;
    if(id=="length")return t.length?t.length:t.duration()-t.start;
    return roundToInt(player.gain.load()*100);
}
void Station::setValue(String id,int v){
    if(id=="volume"){player.gain=std::clamp(v,0,100)*.01f;repaint();return;}
    auto& t=kit.lane[row];
    if(id=="bpm")kit.bpm=std::clamp(v,30,300);
    else if(id=="db")t.db=std::clamp(v,-48,6);
    else if(id=="pitch")t.pitch=std::clamp(v,-24,24);
    else if(id=="start"){
        t.start=std::clamp(v,0,std::max(0,t.duration()-1));
        if(t.length>t.duration()-t.start)t.length=0;
    }else if(id=="length")t.length=v>=t.duration()-t.start||!t.sample?0:std::max(1,v);
    if(id!="bpm")player.pad.offer();
    changed();
}
void Station::startNumber(String id){
    for(auto& z:zones)if(z.key==id){
        field=id;number.setBounds(z.area.reduced(2));number.setText(String(value(id)),false);
        number.setVisible(true);number.toFront(true);number.grabKeyboardFocus();number.selectAll();return;
    }
}
void Station::finishNumber(bool apply){
    if(field.isEmpty())return;
    auto id=field;field.clear();auto text=number.getText();number.setVisible(false);
    if(apply&&text.isNotEmpty()){
        if((text.startsWithChar('-')?text.substring(1):text).containsOnly("0123456789")&&text!="-"){
            if(value(id)!=text.getIntValue()){if(id!="volume")remember();setValue(id,text.getIntValue());}
        }else say("Type a whole number.");
    }
    if(isShowing())grabKeyboardFocus();
}
void Station::action(const String& key,bool shift){
    auto& t=kit.lane[row];
    if(key=="play")play();
    else if(key=="stop")stop();
    else if(key=="tap"){
        armed=!armed;if(armed&&!playing){play();if(!playing)armed=false;}
        if(armed)say("Tap in armed. Use pads 1 to 8. Shift adds an accent. Stop disarms.");
    }
    else if(key=="open")choose(1);
    else if(key=="lift")choose(4);
    else if(key=="slicer"){
        auto app=home().getParentDirectory().getParentDirectory().getSiblingFile("Slicer")
              .getChildFile("playtests/2026-12-23-Tutorial/Slicer.exe");
        if(!app.existsAsFile()||!app.startAsProcess())say("Open Slicer separately, then drag the loop to A.");
        else say("In Slicer, click Drums. Set A to 1/16 at "+String(kit.bpm)+" BPM before dropping the loop.");
    }
    else if(key=="save")choose(2);
    else if(key=="export"){
        if(ready!=revision)renderNow();
        if(canSend())choose(3);else say("Add an audible hit before exporting.");
    }
    else if(key=="undo"||key=="redo")undo(key=="redo");
    else if(key=="device")deviceMenu();
    else if(key=="guide"){guide=guide<0?0:-1;noticeTicks=0;}
    else if(key=="nextHelp"){guide=guide==10?-1:guide+1;noticeTicks=0;}
    else if(key=="prevHelp"){guide=std::max(0,guide-1);noticeTicks=0;}
    else if(key=="cut"||key=="spill"){
        bool tight=key=="cut";if(kit.tight!=tight){remember();kit.tight=tight;changed();}
    }else if(key=="add"||key=="duplicate"){
        if(kit.bars>=maxBars){say("Four bars in use. Select a bar to edit it.");return;}
        remember();
        if(key=="duplicate")kit.copyBar(page,kit.bars);
        else ++kit.bars;
        page=kit.bars-1;changed();
    }else if(key=="remove"&&kit.bars>1){
        remember();kit.bars--;page=std::min(page,kit.bars-1);changed();say("Last bar hidden. Press + to restore it.");
    }else if(key.startsWith("page")){
        int n=key.getTrailingIntValue();
        if(n<kit.bars)page=n;else say("Press + to extend the pattern or Duplicate to copy the current bar.");
    }else if(key=="clearBar"){
        remember();for(auto& lane:kit.lane)std::fill_n(lane.hit.begin()+page*width,width,0);
        changed();say("Bar cleared. Ctrl+Z restores it.");
    }else if(key=="clearLane"){
        remember();std::fill_n(t.hit.begin()+page*width,width,0);changed();
        say("Row cleared on this bar. Ctrl+Z restores it.");
    }else if(key=="prev"||key=="next"){
        if(bank.isEmpty()){choose(0);return;}
        int i=bank.indexOf(pathOf(t.sample));
        if(i<0)i=key=="prev"?0:-1;
        replace(row,{bank[(i+(key=="prev"?-1:1)+bank.size())%bank.size()]});
    }else if(key=="reverse"){remember();t.reverse=!t.reverse;player.pad.offer();changed();}
    else if(key.startsWith("hear"))audition(key.getTrailingIntValue(),shift);
    else if(key.startsWith("bank"))menu(key.getTrailingIntValue());
    else if(key.startsWith("file")){row=key.getTrailingIntValue();choose(0);}
    else if(key.startsWith("mute")||key.startsWith("solo")){
        remember();row=key.getTrailingIntValue();auto& lane=kit.lane[row];
        if(key.startsWith("mute"))lane.mute=!lane.mute;else lane.solo=!lane.solo;
        changed();
    }else if(key=="preview")audition(row,shift,false);
    repaint();
}

void Station::mouseMove(const MouseEvent& e){
    hover=at(e.getPosition());hoverRow=whichRow(e.y);
    auto cursor=MouseCursor::NormalCursor;
    if(hover=="transfer"||hover=="sendHit")cursor=MouseCursor::DraggingHandCursor;
    else if(hover=="trimIn"||hover=="trimOut")cursor=MouseCursor::LeftRightResizeCursor;
    else if(numeric(hover))cursor=MouseCursor::UpDownResizeCursor;
    else if(hover.isNotEmpty())cursor=MouseCursor::PointingHandCursor;
    setMouseCursor(cursor);repaint();
}
void Station::mouseDown(const MouseEvent& e){
    finishNumber(true);if(isShowing())grabKeyboardFocus();
    origin=e.getPosition();moved=dragStarted=false;press=at(origin);noticeTicks=0;
    paintRow=-1;
    if(press=="step"){
        int r=whichRow(e.y),s=whichStep(e.x);if(r<0||s<0)return;
        remember();row=paintRow=r;lastCell=s;
        auto& current=kit.lane[row].hit[page*width+s];
        stroke=e.mods.isRightButtonDown()?0:e.mods.isShiftDown()?2:current?0:1;
        current=uint8_t(stroke);changed();
        if(stroke&&!playing&&player.online&&kit.audible(row))audition(row,stroke==2,false);
        return;
    }
    if(numeric(press)){
        initialValue=value(press);
        if(e.mods.isCtrlDown()||e.mods.isRightButtonDown()){
            if(press!="volume")remember();
            setValue(press,press=="bpm"?150:press=="db"?-6:press=="length"?kit.lane[row].duration():press=="volume"?45:0);
            press.clear();
        }
        return;
    }
    if(press=="trimIn"||press=="trimOut"){
        trimEnd=kit.lane[row].start+value("length");return;
    }
    if(press=="transfer"||press=="sendHit")return;
    action(press,e.mods.isShiftDown());
}
void Station::mouseDrag(const MouseEvent& e){
    if(press=="step"&&paintRow>=0){
        int pos=whichStep(std::clamp(e.x,gridX,1164));
        if(pos<0||pos==lastCell)return;
        auto& h=kit.lane[paintRow].hit;
        for(int i=std::min(pos,lastCell);i<=std::max(pos,lastCell);++i)h[page*width+i]=uint8_t(stroke);
        lastCell=pos;changed();return;
    }
    if(!moved&&origin.getDistanceFrom(e.getPosition())<4)return;
    if(press=="transfer"||press=="sendHit"){
        if(!dragStarted){dragStarted=true;transfer(press=="sendHit");}
        return;
    }
    if(numeric(press)){
        if(!moved&&press!="volume")remember();
        moved=true;
        float speed=(press=="start"||press=="length")?std::max(1.f,kit.lane[row].duration()/200.f):.5f;
        if(e.mods.isShiftDown())speed=.2f;
        setValue(press,initialValue+roundToInt((origin.y-e.y)*speed));return;
    }
    if(press=="trimIn"||press=="trimOut"){
        auto& t=kit.lane[row];if(!t.sample)return;
        if(!moved)remember();moved=true;
        int ms=roundToInt((e.x-244)*t.duration()/287.f);
        if(press=="trimIn"){
            t.start=std::clamp(ms,0,trimEnd-1);
            t.length=trimEnd==t.duration()?0:trimEnd-t.start;
        }else t.length=ms>=t.duration()?0:std::max(1,ms-t.start);
        player.pad.offer();changed();
    }
}
void Station::mouseUp(const MouseEvent&){
    if(!moved&&numeric(press))startNumber(press);
    if(!dragStarted&&press=="transfer")say("Drag this handle onto Slicer lane A. Set A to 1/16 at "+String(kit.bpm)+" BPM.");
    if(!dragStarted&&press=="sendHit")say("Drag this handle to lane B in Slicer. Set B to One hit.");
    press.clear();paintRow=-1;repaint();
}
void Station::mouseWheelMove(const MouseEvent& e,const MouseWheelDetails& wheel){
    auto id=at(e.getPosition());
    if(!wheel.deltaY||!numeric(id))return;
    finishNumber(true);if(id!="volume")remember();
    int n=(id=="start"||id=="length")&&!e.mods.isShiftDown()?5:1;
    setValue(id,value(id)+(wheel.deltaY>0?n:-n));
}
bool Station::keyPressed(const KeyPress& k){
    if(field.isNotEmpty())return false;
    int code=k.getKeyCode();auto mods=k.getModifiers();
    if(code==KeyPress::escapeKey){stop();guide=-1;return true;}
    if(code==KeyPress::spaceKey){play();return true;}
    if(code==KeyPress::F1Key){action("guide",false);return true;}
    if(mods.isCommandDown()){
        if(code=='Z'||code=='Y'){undo(code=='Y'||mods.isShiftDown());return true;}
        if(code=='O'||code=='S'||code=='E'){action(code=='O'?"open":code=='S'?"save":"export",false);return true;}
        return false;
    }
    if(code>='1'&&code<='8'){
        int i=code-'1';
        if(!keys[i]){keys[i]=true;audition(i,mods.isShiftDown());}
        return true;
    }
    if(code==KeyPress::leftKey||code==KeyPress::rightKey){
        page=(page+kit.bars+(code==KeyPress::leftKey?-1:1))%kit.bars;repaint();return true;
    }
    if(code==KeyPress::upKey||code==KeyPress::downKey){
        row=(row+rows+(code==KeyPress::upKey?-1:1))%rows;repaint();return true;
    }
    if(code=='R'){action("reverse",false);return true;}
    return false;
}
bool Station::keyStateChanged(bool){
    for(int i=0;i<rows;i++)if(!KeyPress::isKeyCurrentlyDown('1'+i))keys[i]=false;
    return false;
}
}
