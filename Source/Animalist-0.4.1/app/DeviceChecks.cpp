// SPDX-License-Identifier: AGPL-3.0-only
#include "Panel.h"
#include "Exports.h"
#include "Lessons.h"
#include <algorithm>
namespace studio {
using namespace emx;
using namespace juce;
struct Diagnostics {
    File dir;
    Runtime runtime;
    Panel ui;
    float scale=1.f;
    float l[512]{},r[512]{};
    String log;
    int passed=0,failed=0;
    explicit Diagnostics(const File& root):dir(root),ui(runtime,false) {}
    void check(bool ok,const String& caption){
        log<<(ok?"PASS ":"FAIL ")<<caption<<"\n";
        if(ok)++passed;else ++failed;
    }
    const Snapshot& now(){return runtime.link.view().state;}
    void run(int n=512){
        runtime.link.flush();
        while(n>0){const int k=std::min(n,512);runtime.link.audio(l,r,k);n-=k;}
        runtime.link.read();
    }
    void draw(const String& name={}){
        ui.setSize(roundToInt(Panel::designWidth*scale),roundToInt(ui.layoutHeight()*scale));
        Image p=ui.createComponentSnapshot(ui.getLocalBounds(),true,1.f);
        if(name.isNotEmpty()){
            PNGImageFormat png;
            FileOutputStream out(dir.getChildFile(name+".png"));
            check(out.openedOk()&&png.writeImageToStream(p,out),"Saved "+name);
        }
    }
    MouseEvent ev(float x,float y,float origin,bool shift=false){
        float top=float(ui.headerHeight());
        return MouseEvent(Desktop::getInstance().getMainMouseSource(),{x*scale,(top+y)*scale},
            ModifierKeys(ModifierKeys::leftButtonModifier|(shift?ModifierKeys::shiftModifier:0)),0,0,0,0,0,
            &ui,&ui,Time::getCurrentTime(),{x*scale,(top+origin)*scale},Time::getCurrentTime(),1,y!=origin);
    }
    void click(float x,float y,bool shift=false){
        auto e=ev(x,y,y,shift);ui.mouseDown(e);ui.mouseUp(e);run();draw();
    }
    void drag(float x,float y,float dy){
        auto a=ev(x,y,y);ui.mouseDown(a);
        auto b=ev(x,y+dy,y);ui.mouseDrag(b);ui.mouseUp(b);run();draw();
    }
    void key(int code){
        ui.keyPressed(KeyPress(code,{},0));run();draw();
    }
    void verifyPage(const String& page){
        bool inside=true,buttons=true,mode=true;
        for(auto& h:ui.hits){
            inside&=Rectangle<float>(0,0,1120,738).contains(h.rect);
            const auto c=h.rect.getCentre();
            const auto idx=ui.hit({c.x*scale,(c.y+ui.headerHeight())*scale});
            buttons&=idx>=0 && &ui.hits[size_t(idx)]==&h;
            mode&=h.command.op!=Op::Gen && h.command.op!=Op::Weave;
        }
        check(inside&&buttons,"Every control centre reachable on "+page);
        check(mode,"No generation or dialogue switch on "+page);
    }
    void pass(float z){
        scale=z;
        runtime.link.replace(factory());runtime.link.begin(48000);
        ui.title=animal?"Canopy":"Rainforest";ui.switchPage(0);ui.showMenu(Panel::ClosedPage);
        ui.saved=now().revision;ui.theme=Panel::canopyId;ui.tab=0;
        draw();check(now().gen&&!now().playing&&now().session.instrument==instrument,"ready to generate, stopped");
        click(78,93);run(14600);
        check(now().playing&&now().gen&&now().weave==animal,"one click starts the correct generator");
        String suffix=z==1.f?"":"-150";
        draw(String(unitName)+suffix);verifyPage("home");
        if(animal){
            click(796,98);check(now().gen&&now().weave,"generation badge is read only");
            key('L');check(now().session.streamMute[4]==1,"group keyboard mute");
            click(786,32);check(!now().session.streamMute[4],"group mouse restore");
            click(192,566,true);check(now().session.streamMute[0]&&now().streamGate[0]>0,"one-bar fade");
            key('1');check(!now().session.streamMute[0],"restore voice");
            click(472,202);check(ui.panelPage==1 && ui.deviceVoice==0,"open voice from mixer");
            draw("Voice-Lab"+suffix);verifyPage("voice lab");
            click(543,167);check(ui.deviceVoice==2,"voice 3");
            click(741,162);check(now().session.patterns[0].devices.voice[2][VLength]==34,"chatter preset");
            auto hits=now().session.patterns[0].devices.hits[1];click(324,604);
            check(now().session.patterns[0].devices.hits[1]==(hits^1),"accent editing");
            click(503,33);check(ui.panelPage==2,"open master");
            verifyPage("master");
            draw("Master-FX"+suffix);
            click(759,195);check(now().session.master.value[Equaliser]==3,"radio EQ");
            drag(106,202,-40);check(now().session.master.value[Speed]>100,"live speed drag");
            drag(223,202,75);check(now().session.master.value[Layers]<3,"layer drag");
            drag(432,288,-40);drag(899,388,-33);
            check(now().session.master.value[AttackMs]>6 && now().session.master.value[CrushMix]>0,"envelope and crusher");
            click(238,341);run(48000);check(now().held,"infinite latch");
            draw("Infinite"+suffix);
            click(233,341);check(!now().held&&now().session.master.value[Feedback]==42,"release restores feedback");
            click(219,346);click(74,397);check(!now().held&&now().session.master.value[Feedback]<100,"clear delay");
            key('D');check(ui.panelPage==0,"D cycles pages");
        }else{
            key('L');key('1');check(now().session.streamMute[0]==0&&now().session.streamMute[4]==0,"no hidden animal shortcuts");
            for(int i=0;i<6;++i){
                click(553.f+97*i,155);
                check(ui.tab==i,"groove tab "+String(i+1));
                verifyPage("tab "+String(i+1));
            }
            click(488,34);check(ui.panelPage==1,"rain kick page");
            draw("Rain-Kick"+suffix);verifyPage("rain kick");
            click(272,462);check(now().session.patterns[0].devices.kick[KBend]==96,"up bend");
            auto v=now().session.patterns[0].steps[Kick][2];click(461,445);
            check(now().session.patterns[0].steps[Kick][2]==1-v,"same kick row");
            key('D');check(ui.panelPage==0,"groove return");
        }
        key(KeyPress::F1Key);check(ui.menuPage==Panel::HelpPage,"F1 tutorials");
        draw("Tutorials"+suffix);
        const auto revision=now().revision;
        for(int i=0;i<10;++i){
            click(741,190+i*40.5f);
            check(ui.menuPage==Panel::GuidePage && ui.lessonId==i,"open lesson "+String(i+1));
            if(z==1.f)draw("Lesson-"+String(i+1));
            click(801,608);check(ui.menuPage==Panel::ClosedPage && ui.panelPage==guide[i].page,"lesson jumps to panel "+String(i+1));
            key(KeyPress::F1Key);
        }
        check(now().revision==revision&&now().playing,"lessons leave playback and edits intact");
        key(KeyPress::escapeKey);check(!now().playing&&now().gen&&now().weave==animal,"escape closes tutorial and stops");
        click(81,93);click(636,91);run(86200);
        check(now().session.slot==1&&now().gen&&now().weave==animal,"switch retains fixed mode");
        click(244,91);check(now().playing&&now().gen&&now().weave==animal,"reset retains fixed mode");
        click(160,94);check(!now().playing&&now().gen,"stopped and armed");
        runtime.link.quiesced();
    }
    void files(){
        auto s=factory();Bank b{};
        if(animal){s.master.value[CrushMix]=37;s.master.value[Equaliser]=3;s.master.value[Speed]=125;s.master.value[Feedback]=100;}
        auto session=dir.getChildFile("Presets.emxstudy");
        Session back;
        check(writeSession(session,s,b)&&readSession(session,back,b)&&encode(s)==encode(back)&&back.instrument==instrument,
          "session round trip with master settings");
        check(ui.openFrom(session)&&now().session.instrument==instrument,"open through panel");
        auto other=s;other.instrument=animal?Tribalist:Animalist;
        auto foreign=dir.getChildFile("Other.emxstudy");
        check(writeSession(foreign,other,b)&&!ui.openFrom(foreign),"reject other instrument without replacing");
        auto previous=dir.getChildFile("Previous.emxstudy");
        check(writeSession(previous,forest(),b)&&ui.openFrom(previous)&&!ui.quickSaveReady()&&now().session.instrument==instrument,"migrate previous session and protect original");
        for(auto ver:{"v3","v4","v5"}){
            auto original=dir.getParentDirectory().getChildFile(String(ver)+".emxstudy");
            if(original.existsAsFile()){
                MemoryBlock before,after;
                check(original.loadFileAsData(before)&&ui.openFrom(original)&&!ui.quickSaveReady()&&now().gen&&
                    now().session.instrument==instrument&&original.loadFileAsData(after)&&before==after,
                    String("Open archived ")+ver+" with the device locked and original protected");
            }
        }
        auto asset=std::make_shared<Asset>();asset->name="Grain.wav";asset->rate=48000;
        for(int i=0;i<14400;++i)asset->pcm.push_back(float(.15*std::sin(.037*i)));
        b[0]=asset;
        if(animal)s.patterns[0].devices.voice[0][VSource]=userBase;
        else s.patterns[0].sound[0].source=userBase;
        auto withAudio=dir.getChildFile("Import.emxstudy"); Bank restored;
        check(writeSession(withAudio,s,b)&&readSession(withAudio,back,restored)&&restored[0]&&restored[0]->pcm==asset->pcm,"embedded audio survives");
        const auto mix=dir.getChildFile("Preview.wav");
        const auto result=writeExport(mix,ExportKind::Mix,8,true,factory(),{});
        check(result.isEmpty()&&mix.getSize()>100000,"mix WAV "+result);
        auto copy=dir.getChildFile("Master.wav");
        const auto msg=writeExport(copy,ExportKind::Mix,2,false,s,b);
        const int tempo=animal?clockSpeed(s.tempo,s.master):s.tempo;
        check(msg.isEmpty()&&copy.getSize()==44+6*((2400LL*48000*2+tempo-1)/tempo),"export length and imported sample "+msg);
        auto stems=dir.getChildFile("Stems");
        auto stemErr=writeExport(stems,ExportKind::Stems,2,false,factory(),{});
        check(stemErr.isEmpty() && stems.findChildFiles(File::findFiles,false,"*.wav").size()==(animal?4:6),"correct number of stems "+stemErr);
        check(writeExport(dir.getChildFile("Kit"),ExportKind::Kit,1,false,factory(),{}).isNotEmpty()==animal,"only Tribalist exports a drum kit");
        if(animal){
            for(int j:{1,2})check(writeSession(dir.getChildFile(j==1?"Relay.emxstudy":"Long Night.emxstudy"),soundscape(j),{}),"Save extra soundscape");
        }
        auto fac=factory();check(writeSession(dir.getChildFile(String(unitName)+".emxstudy"),fac,{}),"save starter");
        for(int i=1;i<=2;++i){
            auto p=animal?soundscape(i):factory();
            if(!animal){if(i==2)p=localise(after16());else p.slot=1;}
            auto e=writeExport(dir.getChildFile(i==1?"Alternate.wav":"Slow.wav"),ExportKind::Mix,i==1?8:4,true,p,{});
            check(e.isEmpty(),"render variation "+String(i)+" "+e);
        }
    }
};
int runChecks(const File& dir){
    if(dir.createDirectory().failed())return 2;
    auto d=std::make_unique<Diagnostics>(dir);
    d->pass(1.f);d->pass(1.5f);d->files();
    d->log<<"Passed "<<d->passed<<"  Failed "<<d->failed<<"\n";
    if(!dir.getChildFile("checks.txt").replaceWithText(d->log))return 2;
    return d->failed?1:0;
}
int runSaveChecks(const File& dir){return runChecks(dir);}
int runThemeChecks(const File& dir){return runChecks(dir);}
}