// SPDX-License-Identifier: AGPL-3.0-only
#include "Panel.h"
#include "Forest.h"
#include <algorithm>
#include <memory>

namespace studio {
class Window final : public juce::DocumentWindow {
public:
    explicit Window(Runtime& r)
      : DocumentWindow(juce::String(unitName)+" 0.4.1  /  Esoteric Devices",juce::Colour(0xff08161a),allButtons) {
        setUsingNativeTitleBar(true);
        panel=new Panel(r);
        setContentOwned(panel,false);
        setResizable(true,true);
        setResizeLimits(720,475,2280,1520);
        const auto bounds=juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->userArea;
        const double k=std::min({1.0,(bounds.getWidth()-28.)/Panel::designWidth,(bounds.getHeight()-66.)/panel->layoutHeight()});
        centreWithSize(int(Panel::designWidth*k),int(panel->layoutHeight()*k));
        setVisible(true);
        panel->grabKeyboardFocus();
    }
    void closeButtonPressed() override {panel->requestClose();}
private:
    Panel* panel=nullptr;
};

class Application final : public juce::JUCEApplication,private juce::Timer{
public:
    const juce::String getApplicationName() override{return unitName;}
    const juce::String getApplicationVersion() override{return "0.4.1";}
    bool moreThanOneInstanceAllowed() override{return true;}
    void initialise(const juce::String&) override {
        const auto args=getCommandLineParameterArray();
        if(args[0]=="--check" && (args.size()==2||(args.size()==3&&(args[2]=="save"||args[2]=="theme")))){
            const auto dir=juce::File::getCurrentWorkingDirectory().getChildFile(args[1]);
            const auto focused=args[2];
            juce::MessageManager::callAsync([this,dir,focused]{setApplicationReturnValue(focused=="theme"?runThemeChecks(dir):
                focused=="save"?runSaveChecks(dir):runChecks(dir));quit();});return;
        }
        device=std::make_unique<Runtime>();
        device->link.replace(factory());
        if(args[0]=="--soak" && args.size()>=2){
            report=juce::File::getCurrentWorkingDirectory().getChildFile(args[1]);
            seconds=juce::jlimit(1,3600,args.size()>=3?args[2].getIntValue():600);
            device->silentTest=true;
            if(!device->connect()){
                report.replaceWithText("UNAVAILABLE - "+device->error+"\n");
                setApplicationReturnValue(2);quit();return;
            }
            device->link.submit({emx::Op::Play});
            start=juce::Time::getMillisecondCounterHiRes();
            startTimer(32);
            return;
        }
        device->connect();
        window=std::make_unique<Window>(*device);
    }
    void shutdown() override{stopTimer();window.reset();device.reset();}
    void systemRequestedQuit() override{if(window)window->closeButtonPressed();else quit();}
private:
    void timerCallback() override {
        using emx::Op;
        device->tick();
        const auto now=juce::Time::getMillisecondCounterHiRes();
        const double elapsed=(now-start)*.001;
        if(device->connected() && elapsed<seconds){
            auto& b=device->link;
            if(count>8 && !b.view().state.playing)unexpected=true;
            b.submit({Op::Cutoff,0,0,30+(count%92)});
            if(count%12==11)b.submit({Op::CutoffRelease});
            if(count%79==0)b.submit({Op::Mute,emx::firstStream+(count/79)%5,0,(count/395)%2});
            if(animal && count%19==0)b.submit({Op::MasterEdit,0,emx::Feedback,(count/19)%2?100:43});
            if(animal && count%43==0)b.submit({Op::MasterEdit,0,emx::Speed,55+count%180});
            if(count%41==0)b.submit({Op::Mute,emx::Kick,0,(count/41)%2});
            if(count%64==0)b.submit({Op::Slot,0,0,(count/64)%2});
            if(count%8==0)b.submit({Op::Resonance,0,0,count%120});
            if(count%11==0)b.submit({Op::Tube,0,0,count%98});
            if(count%9==0)b.submit({Op::KickBody,emx::Kick,0,count%128});
            if(count%7==0)b.submit({Op::Cutoff,emx::Answer,0,20+count%104});
            if(count%7==1)b.submit({Op::CutoffRelease,emx::Answer});
            if(count%89==0)b.submit({Op::Length,emx::Closed,0,13+(count%4)});
            if(count%27==0)b.submit({Op::Room,emx::Snare,0,count%100});
            if(count%43==0)b.submit({Op::Delay,emx::Answer,0,count%100});
            if(count%173==0)b.submit({Op::Land});
            if(count==230)device->mark();
            ++count;return;
        }
        stopTimer();
        const bool ok=device->connected() && !unexpected && !device->link.failed();
        device->disconnect();
        auto m=device->metrics;
        const bool retained=device->hasMark();
        const bool pass=ok&&(seconds<30||retained)&&m.calls>0&&!m.late&&!m.invalid&&elapsed>=seconds;
        juce::String log;
        log<<(pass?"PASS":"FAIL")<<"  Silent WASAPI shared stereo, engine output cleared after processing\n"
            <<"Endpoint="<<device->name<<" rate="<<device->rate<<" nominal frames="<<device->frames<<"\n"
            <<"Seconds="<<juce::String(elapsed,3)<<" calls="<<juce::String(juce::int64(m.calls))
            <<" frames="<<juce::String(juce::int64(m.frames))<<" sizes="<<m.smallest<<".."<<m.largest<<"\n"
            <<"Worst ms="<<juce::String(m.worstMs,6)<<" max fraction="<<juce::String(m.maxLoad,6)
            <<" overruns="<<juce::String(juce::int64(m.late))<<" faults="<<juce::String(juce::int64(m.invalid))
            <<" unexpected stop="<<int(!ok)<<" edits="<<count<<"\n"
            <<"Start gaps greater than 1.5 previous block periods="<<juce::String(juce::int64(m.lateStarts))
            <<" worst start gap ms="<<juce::String(m.worstGapMs,5)<<" (scheduling clues only)\n"
            <<"Timing mark retained="<<int(retained)<<"\n"
            <<"Endpoint underruns unavailable (output-only JUCE WASAPI). "<<device->error<<"\n";
        const bool wrote=report.replaceWithText(log);
        setApplicationReturnValue(pass&&wrote?0:1);quit();
    }
    std::unique_ptr<Runtime> device;
    std::unique_ptr<Window> window;
    juce::File report;
    int seconds=600,count=0;
    double start=0;
    bool unexpected=false;
};
}
START_JUCE_APPLICATION(studio::Application)
