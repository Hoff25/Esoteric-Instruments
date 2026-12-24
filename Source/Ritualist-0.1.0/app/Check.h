#pragma once
namespace stamp {
struct Check {
    Station s{true};
    File dir,log;
    bool ok=true;
    explicit Check(File d):dir(d),log(d.getChildFile("checks.txt")){}
    void verify(bool pass,String text){
        log.appendText((pass?"PASS  ":"FAIL  ")+text+"\n");ok&=pass;
    }
    void picture(String name){
        auto shot=s.createComponentSnapshot(s.getLocalBounds());
        auto stream=dir.getChildFile(name+".png").createOutputStream();
        verify(stream&&stream->setPosition(0)&&stream->truncate().wasOk()&&PNGImageFormat().writeImageToStream(shot,*stream),name);
    }
    MouseEvent event(int x,int y,int mods=ModifierKeys::leftButtonModifier){
        auto pos=Point<float>(float(x),float(y));auto now=Time::getCurrentTime();
        return MouseEvent(Desktop::getInstance().getMainMouseSource(),pos,ModifierKeys(mods),0,0,0,0,0,&s,&s,now,pos,now,1,false);
    }
    void click(int x,int y,int mods=ModifierKeys::leftButtonModifier){
        auto e=event(x,y,mods);s.mouseDown(e);s.mouseUp(e);
    }
    void edits(){
        auto base=s.kit;
        auto initial=pathOf(base.lane[0].sample);
        auto& t=s.kit.lane[0];
        click(stepX(0)+10,rowY(0)+12);
        verify(t.hit[0]==1,"grid click places hit");
        click(stepX(0)+10,rowY(0)+12,ModifierKeys::shiftModifier|ModifierKeys::leftButtonModifier);
        verify(t.hit[0]==2,"accent a hit");
        click(stepX(0)+10,rowY(0)+12,ModifierKeys::rightButtonModifier);
        verify(t.hit[0]==0,"right click erases");
        s.mouseDown(event(stepX(0)+10,rowY(0)+12));
        s.mouseDrag(event(stepX(15)+8,rowY(1)+2));s.mouseUp(event(stepX(15)+8,rowY(1)+2));
        verify(std::count(t.hit.begin(),t.hit.end(),1)==16&&s.kit.lane[1].hit[0]==0,"rapid stroke fills gaps and stays on row");
        s.keyPressed(KeyPress('Z',ModifierKeys::ctrlModifier,0));
        verify(std::count(t.hit.begin(),t.hit.end(),1)==0,"one undo clears the drag");
        s.action("redo",false);
        verify(t.hit[15]==1,"redo restores stroke");
        click(601,104);verify(!t.hit[0]&&!t.hit[15],"clear row");
        click(348,184);
        click(390,105);
        verify(s.kit.bars==2&&s.page==1&&t.hit[16]==1,"duplicate extends pattern");
        click(253,105);verify(s.kit.bars==1&&s.page==0&&t.hit[16],"minus hides last bar");
        click(298,105);verify(s.kit.bars==2&&t.hit[16],"plus restores hidden bar");
        click(253,105);
        click(605,38);s.number.setText("137");s.number.onReturnKey();
        verify(s.kit.bpm==137,"type tempo");
        MouseWheelDetails w{};w.deltaY=1;
        s.mouseWheelMove(event(606,37),w);verify(s.kit.bpm==138,"tempo wheel");
        click(602,39,ModifierKeys::rightButtonModifier);verify(s.kit.bpm==150,"reset tempo");
        click(690,612);s.number.setText("-5");s.number.onReturnKey();
        verify(t.pitch==-5,"pitch entry");
        s.mouseDown(event(243,596));s.mouseDrag(event(283,594));s.mouseUp(event(283,594));
        verify(t.start>0,"trim left handle");
        s.mouseDown(event(529,639));s.mouseDrag(event(430,639));s.mouseUp(event(430,639));
        verify(t.length>0&&t.length+t.start<t.duration(),"trim right handle");
        s.action("reverse",false);verify(t.reverse,"reverse selection");
        s.filesDropped({s.bank[3].getFullPathName(),s.bank[2].getFullPathName()},85,174);
        verify(pathOf(t.sample)==s.bank[3]&&pathOf(s.kit.lane[1].sample)==s.bank[2]&&
               t.hit[0]&&t.pitch==-5&&!t.start&&!t.length,"multi-drop keeps steps and pitch, resets trim");
        s.filesDropped({initial.getFullPathName(),dir.getChildFile("bad.wav").getFullPathName()},85,174);
        verify(pathOf(t.sample)==s.bank[3],"bad second drop does not partially replace the first row");
        s.undo(false);verify(pathOf(t.sample)==initial&&t.start&&t.reverse,"undo recovers samples and trim");
        s.kit=base;t.hit[15]=2;s.changed();s.renderNow();
        click(265,183);verify(t.mute,"mute");
        click(265,183);click(300,183);verify(t.solo&&!t.mute,"solo");
        click(300,183);
        click(1120,103);s.renderNow();verify(!s.kit.tight&&s.rendered.ghosts>0,"spill warns about extra gate activity");
        click(1030,104);s.renderNow();verify(s.kit.tight&&!s.rendered.ghosts,"cut restores clean rests");
        auto a=s.prepareDrag(false),b=s.prepareDrag(true);
        verify(a==s.prepareDrag(false)&&a.getFileName().contains("150bpm")&&a!=b,"drag reuses same loop file, B remains independent");
        slicer::Project p;p.lane[0].src=slicer::read(a);p.lane[1].src=slicer::read(b);p.lane[1].grid=9;
        for(auto& l:p.lane)l.reset(p.bpm);
        auto m=slicer::render(p);
        verify(m->matches.size()==16&&m->matches.back()==0&&
               std::count(m->matches.begin(),m->matches.end(),-1)==15,"actual A and B drag payloads work in Slicer");
        picture("transfer");
        s.filesDropped({a.getFullPathName()},714,101);
        verify(t.hit[15]&&!t.hit[0]&&pathOf(t.sample)==initial,"drop on Lift rhythm uses timing only");
        s.kit=base;s.changed();s.renderNow();s.guide=-1;
        s.action("guide",false);
        for(int i=0;i<11;++i){verify(s.guide==i&&helpText(i).isNotEmpty(),"guide "+String(i+1));s.action("nextHelp",false);}
        verify(s.guide==-1,"guide closes after last page");
    }
    void decks(){
        Deck d;
        auto buf=std::make_shared<Audio>(4800,Frame{.25f,-.5f});
        d.offer(buf);d.update();bool exact=true;
        for(int i=0;i<9600;i++){
            auto f=d.tick(1,true);exact&=f.l==.25f&&f.r==-.5f;
        }
        d.report();verify(exact&&d.clock==0,"two wraps at exact length");
        for(int i=0;i<1200;i++)d.tick(1,true);
        d.report();int before=d.clock;
        auto replacement=std::make_shared<Audio>(9600,Frame{.07f,.13f});
        d.offer(buf,1,150,true);d.offer(replacement,1,130,true);
        d.update();d.report();
        verify(d.clock==before&&d.slots[d.front].audio==replacement,"live change keeps bar phase and takes newest revision");
        d.offer();d.update();auto f=d.tick(1,true);d.report();
        verify(f.l==0&&f.r==0&&d.clock==-1,"stop discards old voice");
       s.player.online=true;
        s.action("tap",false);s.player.loop.clock=157200;s.audition(0,true);
        verify(s.armed&&s.playing&&s.kit.lane[0].hit[0]==2,"tap rounds near the end to the first step");
        auto& current=s.player.loop;
        current.update();s.prepareDrag(false);current.update();
        verify(current.slots[current.front].audio==s.rendered.audio,"drag immediately after live edit publishes the same revision to playback");
        s.setValue("bpm",189);s.renderNow();current.update();
        verify(current.slots[current.front].audio==s.rendered.audio,"export refresh after live tempo change also updates playback");
        s.stop();verify(!s.armed&&!s.playing,"stop disarms taps");
        s.player.online=false;
    }
    void start(){
        dir.createDirectory();
        log.replaceWithText("Loaded "+File::getSpecialLocation(File::currentExecutableFile).getFullPathName()+"\n");
        if(s.bank.isEmpty()){
            picture("empty");
            verify(!s.kit.lane[0].sample&&!s.rendered.hits,"silent startup without a kit");
            try{
                auto input=dir.getChildFile("input.wav");
                if(input.existsAsFile()){
                    s.filesDropped({input.getFullPathName()},85,174);
                    verify(pathOf(s.kit.lane[0].sample)==input,"drop WAV on empty first row");
                }
                s.kit.bpm=143;s.kit.lane[0].hit[3]=2;
                for(auto ext:{".stamp",".ritualist"}){
                    juce::TemporaryFile doc(dir.getChildFile(String("compat")+ext));
                    saveSession(s.kit,doc.getFile(),s.bankDir);
                    s.kit.bpm=100;s.kit.lane[0].hit[3]=0;
                    StringArray paths{doc.getFile().getFullPathName()};
                    verify(s.isInterestedInFileDrag(paths),String("accept ")+ext);
                    s.filesDropped(paths,0,0);
                    verify(s.kit.bpm==143&&s.kit.lane[0].hit[3]==2&&
                         (!input.existsAsFile()||pathOf(s.kit.lane[0].sample)==input),String("reopen ")+ext);
                }
            }catch(const std::exception& e){verify(false,e.what());}
            auto* app=JUCEApplication::getInstance();app->setApplicationReturnValue(ok?0:1);app->quit();return;
        }
        if(s.bank.size()!=49||!s.kit.lane[0].sample){
            verify(false,"Use an empty bank or the local test kit for this check.");
            auto* app=JUCEApplication::getInstance();app->setApplicationReturnValue(1);app->quit();return;
        }
        verify(s.bank.size()==49&&std::all_of(s.kit.lane.begin(),s.kit.lane.end(),[](auto& t){return bool(t.sample);}),"local kit ready");
        verify(!s.playing&&!s.armed&&!s.rendered.hits&&s.rendered.peak==0,"startup silent and grid empty");
        picture("panel");
        s.action("guide",false);picture("guide");
        s.action("guide",false);
        try{edits();decks();}catch(const std::exception& e){verify(false,e.what());}
        s.player.open();
        log.appendText("Output "+s.player.name+" muted after metering. "+s.player.error+"\n");
        if(s.player.online){
            s.audition(0);
            s.setValue("bpm",148);s.request();s.setValue("bpm",173);
        }
        Timer::callAfterDelay(550,[this]{
            verify(s.ready==s.revision&&s.rendered.bpm==173,"worker discards superseded tempo and publishes newest edit");
            verify(s.player.online&&s.player.blocks>0&&s.player.peak>0,"WASAPI callback and muted pad");
            auto* app=JUCEApplication::getInstance();app->setApplicationReturnValue(ok?0:1);app->quit();
        });
    }
};
}
