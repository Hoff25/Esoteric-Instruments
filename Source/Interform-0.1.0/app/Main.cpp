#undef JUCE_STANDALONE_APPLICATION
#define JUCE_STANDALONE_APPLICATION 1
#include "Rack.h"
namespace inter {
struct Station final:Component,private Timer,FileDragAndDropTarget {
    Rack rack;
    struct Strip {
        TextButton open,play,loop;
        ComboBox source;
    } lane[2];
    TextButton play,stop,monitor,audio,record,write,save,load;
    std::unique_ptr<AudioProcessorEditor> editor;
    std::unique_ptr<FileChooser> chooser;
    std::thread bounce;
    std::atomic<int> result{0};
    String notice;int remaining=0;bool recording=false;
    Component::SafePointer<DialogWindow> dialog;
    explicit Station(bool useDevice=true){
        setOpaque(true);setSize(1000,744);
        editor.reset(rack.fx.createEditorAndMakeActive());addAndMakeVisible(*editor);
        editor->setBounds(0,0,1000,572);setLookAndFeel(&editor->getLookAndFeel());
        for(int i=0;i<2;++i){
            auto& laneUI=lane[i];int y=586+41*i;
            auto& cb=laneUI.source;addAndMakeVisible(cb);cb.setBounds(48,y,137,30);
            cb.addItem("Audio file",1);
            for(int j=1;j<=8;j++)cb.addItem("Input "+String(j),j+1);
            for(int j=0;j<4;j++)cb.addItem("Inputs "+String(2*j+1)+" + "+String(2*j+2),10+j);
            cb.setSelectedId(1,dontSendNotification);
            cb.onChange=[this,i]{
                int route=lane[i].source.getSelectedId()-1;
                rack.track[i].route=route;rack.fx.reset();
                if(route&&!rack.monitor)say("Select channels in Audio + MIDI, then switch on Live input.");
            };
            button(laneUI.open,195,y,290,"Load file...",[this,i]{choose(i);});
            button(laneUI.play,495,y,70,"Play",[this,i]{auto& t=rack.track[i];t.play=!t.play;});
            button(laneUI.loop,572,y,65,"Loop",[this,i]{auto& t=rack.track[i];t.loop=!t.loop;});
        }
        button(play,660,586,99,"Play both",[this]{rack.restart=true;});
        button(stop,766,586,65,"Stop",[this]{rack.halt=true;});
        button(monitor,839,586,141,"Live input off",[this]{
            if(!rack.inputs){say("Enable inputs in Audio + MIDI first. Use headphones to prevent feedback.");settings();return;}
            rack.monitor=!rack.monitor;rack.fx.reset();
        });
        button(record,660,627,99,"Record",[this]{
            if(recording)finishRecording();else if(rack.manager.getCurrentAudioDevice())choose(4);else say("Choose an output device first.");
        });
        button(write,766,627,214,"Export WAV...",[this]{
            if(rack.track[0].route||rack.track[1].route){say("Use Record for live inputs, or select Audio file for both lanes.");return;}
            if(!rack.track[0].clip&&!rack.track[1].clip){say("Load a file to export.");return;}
            choose(5);
        });
        write.setTooltip("One pass of the longer file. Shorter files follow Loop. The room decay is included.");
        button(audio,20,675,136,"Audio + MIDI",[this]{settings();});
        button(load,164,675,124,"Open session",[this]{choose(2);});
        button(save,296,675,124,"Save session",[this]{choose(3);});
        if(useDevice){
            auto error=rack.open();
            if(error.isNotEmpty())say(error);
        }
        timerCallback();startTimerHz(24);
    }
    void button(TextButton& b,int x,int y,int w,String label,std::function<void()> fn){
        addAndMakeVisible(b);b.setBounds(x,y,w,30);b.setButtonText(label);b.onClick=std::move(fn);
    }
    ~Station()override{
        stopTimer();if(dialog)dialog->exitModalState(0);
        if(recording)finishRecording();if(bounce.joinable())bounce.join();
        setLookAndFeel(nullptr);editor.reset();
    }
    void finishRecording(){
        {const ScopedLock guard(rack.manager.getAudioCallbackLock());rack.recorder.on=false;}rack.recorder.stop();recording=false;
        say(rack.recorder.failed?"Recording interrupted. Verify the WAV before using it.":"Recording saved.");
    }
    void say(String msg){notice=msg;remaining=144;repaint();}
    void settings(){
        if(dialog){dialog->toFront(true);return;}
        rack.monitor=false;
        auto* select=new AudioDeviceSelectorComponent(rack.manager,0,8,2,2,true,false,false,false);
        select->setSize(540,505);
        DialogWindow::LaunchOptions o;o.content.setOwned(select);o.dialogTitle="Interform   /   Audio + MIDI";
        o.dialogBackgroundColour=Colour(0xff1a2225);o.useNativeTitleBar=true;o.componentToCentreAround=this;
        dialog=o.launchAsync();
    }
    void read(int i,const File& f){
        if(!rack.load(i,f)){say("Cannot read that file. Use a supported recording up to 48 million frames.");return;}
        lane[i].source.setSelectedId(1,dontSendNotification);say(f.getFileName()+" loaded.");
    }
    void choose(int action){
        bool saving=action>=3;
        String suffix=action<2?"*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg":action<=3?"*.ifsession":"*.wav";
        String titles[]={"Load A","Load B","Open session","Save session","Record output","Export WAV"};
        chooser=std::make_unique<FileChooser>(titles[action],File{},suffix);
        int flags=FileBrowserComponent::canSelectFiles|(saving?FileBrowserComponent::saveMode|FileBrowserComponent::warnAboutOverwriting:FileBrowserComponent::openMode);
        chooser->launchAsync(flags,[safe=SafePointer<Station>(this),action](const FileChooser& fc){
            File f=fc.getResult();if(!safe||f==File{})return;
            auto& s=*safe.getComponent();auto& r=s.rack;
            if(action<2){s.read(action,f);return;}
            if(action==2){
                if(!r.openSession(f)){s.say("Could not restore. Check the original files. Current session kept.");return;}
                for(int i=0;i<2;++i)s.lane[i].source.setSelectedId(1+r.track[i].route,dontSendNotification);
                s.say("Session restored. Live monitoring is off.");return;
            }
            File dest=f.withFileExtension(action==3?"ifsession":"wav");
            if(r.protectedFile(dest)||(dest!=f&&dest.existsAsFile())){s.say("Choose a new file name to avoid overwriting a source.");return;}
            if(action==3){s.say(r.saveSession(dest)?"Session saved. Keep source files in place.":"Could not save.");return;}
            if(action==4){
                s.recording=r.recorder.start(dest,r.rate);
                if(!s.recording)s.say("Cannot start recording.");return;
            }
            if(s.bounce.joinable())s.bounce.join();
            s.result=1;
            s.bounce=std::thread([&s,dest,job=Bounce(r)]{s.result=job.write(dest)?2:3;});
        });
    }
    bool isInterestedInFileDrag(const StringArray& f)override{return f.size()>=1&&!recording;}
    void filesDropped(const StringArray& f,int,int y)override{
        if(recording||!f.size())return;
        if(f.size()==1)read(y>=622?1:0,File(f[0]));
        else for(int i=0;i<2;i++)read(i,File(f[i]));
    }
    void timerCallback()override{
        for(int i=0;i<2;i++){
            auto& t=rack.track[i];auto& row=lane[i];bool file=!t.route;
            row.open.setEnabled(!recording&&file);
            int k=t.route;
            row.open.setButtonText(file?(t.clip?t.clip->file.getFileName():"Load file..."):(rack.inputs<(k<=8?k:2*(k-8))?"Input unavailable":rack.monitor?"Live":"Monitoring off"));
            row.play.setButtonText(t.play?"Pause":"Play");row.play.setEnabled(file&&bool(t.clip));
            row.loop.setToggleState(t.loop,dontSendNotification);row.loop.setEnabled(file&&bool(t.clip));
        }
        if(recording&&rack.recorder.failed)finishRecording();
        record.setButtonText(recording?"End rec":"Record");record.setToggleState(recording,dontSendNotification);
        monitor.setToggleState(rack.monitor,dontSendNotification);monitor.setButtonText(rack.monitor?"Live input on":"Live input off");
        audio.setEnabled(!recording);load.setEnabled(!recording);write.setEnabled(result!=1&&!recording);
        if(result>1){say(result==2?"Stereo WAV exported.":"Export failed.");result=0;}
        if(remaining>0)--remaining;
        repaint(0,572,1000,172);
    }
    void paint(Graphics& g)override{
        g.fillAll(Colour(0xff1a2225));g.setFont(Font(FontOptions("Segoe UI",15,Font::bold)));
        for(int i=0;i<2;i++){
            g.setColour(Colour(i?0xffffb16e:0xff6ae3d5));g.drawText(i?"B":"A",20,586+41*i,25,30,Justification::centredLeft);
            if(!rack.track[i].route)g.fillRect(195,618+41*i,int(290*rack.track[i].progress),2);
        }
        g.setColour(Colour(0xffa5b4b6));g.setFont(Font(FontOptions("Segoe UI",14,Font::plain)));
        auto* d=rack.manager.getCurrentAudioDevice();
        g.drawFittedText(d?d->getName()+"    /    "+String(int(rack.rate))+" Hz    /    "+String(d->getCurrentBufferSizeSamples())+" samples":"No audio device. Open Audio + MIDI to choose an output.",430,675,548,30,Justification::centredRight,1);
        g.drawText(result==1?"Exporting...":recording?"Recording stereo output. Press End rec to save.":remaining?notice:"Drop two files for A and B, or choose active inputs. Esc stops playback and disables live monitoring.",20,708,960,27,Justification::centredLeft);
    }
    bool keyPressed(const KeyPress& k)override{
        if(k==KeyPress::escapeKey){rack.halt=true;return true;}return false;
    }
};
struct Fit:Component{
    Station station;
    Fit(){addAndMakeVisible(station);setSize(1000,744);}
    void resized() override{
        float s=std::min(getWidth()/1000.f,getHeight()/744.f);
        if(s>0)station.setTransform(AffineTransform::scale(s));
    }
};
class Window final:public DocumentWindow{
public:
    Window():DocumentWindow("Interform   /   Esoteric Instruments",Colour(0xff111618),allButtons){
        setUsingNativeTitleBar(true);
        setContentOwned(new Fit,true);setResizable(true,true);
        getConstrainer()->setFixedAspectRatio(1000./744.);
        setResizeLimits(720,536,2000,1488);
        auto area=Desktop::getInstance().getDisplays().getPrimaryDisplay()->userArea;
        double scale=std::min({1.,double(area.getWidth()-28)/1000.,double(area.getHeight()-66)/744.});
        centreWithSize(roundToInt(1000*scale),roundToInt(744*scale));setVisible(true);
    }
    void closeButtonPressed()override{JUCEApplication::getInstance()->systemRequestedQuit();}
};
class App final:public JUCEApplication {
    std::unique_ptr<Window> win;
    std::unique_ptr<Station> check;
    File log;
public:
    const String getApplicationName()override{return "Interform";}
    const String getApplicationVersion()override{return "0.1.0";}
    bool moreThanOneInstanceAllowed()override{return true;}
    void initialise(const String&)override{
        auto args=getCommandLineParameterArray();
        if(args.size()==2&&args[0]=="--check"&&args[1].startsWith("docs/logs/")&&!args[1].contains("..")){
            log=File::getCurrentWorkingDirectory().getChildFile(args[1]);
            auto dir=File::getCurrentWorkingDirectory().getSiblingFile("Slicer").getChildFile("reference/tests");
            check=std::make_unique<Station>(false);auto& r=check->rack;
            r.muted=true;
            log.replaceWithText("Loaded "+File::getSpecialLocation(File::currentExecutableFile).getFullPathName()+"\n");
            if(!r.load(0,dir.getChildFile("A-drums.wav"))||!r.load(1,dir.getChildFile("B-metal.wav"))){
                log.appendText("FAIL  example input load\n");setApplicationReturnValue(2);quit();return;
            }
            r.fx.factory(0);auto error=r.open();r.restart=true;
            log.appendText("Device status "+error+"\n");
            Timer::callAfterDelay(1100,[this]{
                auto& r=check->rack;
                auto image=check->createComponentSnapshot(check->getLocalBounds());
                auto stream=log.withFileExtension("png").createOutputStream();
                bool ok=stream&&PNGImageFormat().writeImageToStream(image,*stream);
                auto* dev=r.manager.getCurrentAudioDevice();
                log.appendText((dev?dev->getName():"No device")+" at "+String(r.rate.load())+" Hz, muted after metering\n");
                log.appendText("Blocks "+String(r.callbacks.load())+"\n");
                bool alive=r.callbacks>0&&r.fx.hasB&&r.track[0].progress>0&&r.track[1].progress>0&&!r.monitor;
                log.appendText(String(alive?"PASS":"FAIL")+"  two file transports, monitoring off\n");
                log.appendText(String(ok?"PASS":"FAIL")+"  render editor\n");
                setApplicationReturnValue(ok&&alive?0:1);quit();
            });
        }else win=std::make_unique<Window>();
    }
    void systemRequestedQuit()override{quit();}
    void shutdown()override{win.reset();check.reset();}
};
}
START_JUCE_APPLICATION(inter::App)
