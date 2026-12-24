#include "Rack.h"
#include <cstdio>
using namespace inter;
namespace {
int errors=0;
void check(bool good,String label){std::printf("%s  %s\n",good?"PASS":"FAIL",label.toRawUTF8());if(!good)++errors;}
struct Input {
    std::array<std::array<float,256>,4> samples{};
    const float* ptr[4]{};float a[256]{},b[256]{};float* out[2]{a,b};
    Input(){for(int i=0;i<4;i++){samples[i].fill((i+1)*.03125f);ptr[i]=samples[i].data();}}
    void play(Rack& r,int n=24){for(int j=0;j<n;j++)r.audioDeviceIOCallbackWithContext(ptr,4,out,2,256,{});}
};
void collect(Component& c,String& names){
    if(auto* b=dynamic_cast<Button*>(&c))names+=b->getButtonText();
    for(auto* child:c.getChildren())collect(*child,names);
}
void simulate(Processor& p){
    auto layout=p.getBusesLayout();
    layout.inputBuses.set(1,AudioChannelSet::stereo());
    check(p.setBusesLayout(layout),"stereo auxiliary bus");
    p.prepareToPlay(48000,96);
    AudioBuffer<float> data(4,96);MidiBuffer midi;
    p.factory(0);p.change(Monitor,2);
    for(int j=0;j<90;j++){
        for(int ch=0;ch<4;ch++)FloatVectorOperations::fill(data.getWritePointer(ch),.03125f*(ch+1),96);
        p.processBlock(data,midi);
    }
    check(data.getSample(0,0)==.09375f&&data.getSample(1,0)==.125f,"unprocessed B on main stereo outputs");
    p.change(Split,1);p.reset();
    for(int j=0;j<64;j++){
        for(int ch=0;ch<4;ch++)FloatVectorOperations::fill(data.getWritePointer(ch),.03125f*(ch+1),96);
        p.processBlock(data,midi);
    }
    check(data.getSample(0,0)==.0625f&&data.getSample(1,0)==.0625f,"dual mono uses right channel for B");
    for(int align=0;align<2;align++){
        p.change(Align,float(align));p.reset();
        float err=0;
        for(int block=0;block<56;block++){
            for(int j=0;j<96;j++){
                data.setSample(0,j,.038f);
                data.setSample(1,j,.09f+float((block*96+j)%47)*.001f);
            }
            p.processBlockBypassed(data,midi);
            for(int j=0;j<96;j++){
                int k=block*96+j-2048;
                err=std::max(err,std::abs(data.getSample(1,j)-(k<0?0.f:.09f+float(k%47)*.001f)));
            }
        }
        check(err<.00001f,align?"host bypass preserves delayed right channel with align":"host bypass preserves delayed right channel");
    }
    p.change(Align,0);p.change(Split,0);
    layout.inputBuses.set(1,AudioChannelSet::disabled());
    check(p.setBusesLayout(layout),"disable B bus");
    p.reset();p.processBlock(data,midi);
    check(!p.hasB && data.getMagnitude(0,0,96)==0&&data.getMagnitude(1,0,96)==0,"missing B solo is silent");
    layout.inputBuses.set(0,AudioChannelSet::mono());layout.inputBuses.set(1,AudioChannelSet::mono());layout.outputBuses.set(0,AudioChannelSet::mono());
    check(p.setBusesLayout(layout),"mono main plus mono B");
    p.reset();
    for(int j=0;j<48;j++){
        FloatVectorOperations::fill(data.getWritePointer(1),.2f,96);p.processBlock(data,midi);
    }
    check(std::abs(data.getSample(0,4)-.2f)<1.e-6f,"mono routing");
    p.learn=Y;p.curve[Y]=1;
    midi.addEvent(MidiMessage::controllerEvent(1,48,64),0);p.processBlock(data,midi);p.timerCallback();
    check(p.mapping[Y]==48&&std::abs(p.value(Y)-25.4f)<.1f,"MIDI learn and slow response curve");
    p.change(Mode,2);p.change(X,43.2f);
    for(int j=0;j<48;j++)p.processBlock(data,midi);p.timerCallback();
    check(p.getLatencySamples()==512,"changed mode updates latency");
    MemoryBlock state;p.getStateInformation(state);Processor q;
    q.setStateInformation(state.getData(),int(state.getSize()));
    check(std::abs(q.value(X)-43.2f)<.001f&&q.mapping[Y]==48&&q.value(Mode)==2,"host state and controller recall");
    q.setStateInformation("bad",3);
    check(q.value(Mode)==2,"corrupt state leaves settings alone");
    auto editor=std::unique_ptr<AudioProcessorEditor>(p.createEditorAndMakeActive());String labels;
    collect(*editor,labels);
    check(labels.contains("Result")&&labels.contains("Solo A")&&labels.contains("Solo B"),"monitor buttons");
    check(labels.contains("<")&&labels.contains(">"),"readable previous and next labels");
}
}
int main(){
    ScopedJuceInitialiser_GUI gui;
    auto root=File::getSpecialLocation(File::currentExecutableFile).getParentDirectory().getParentDirectory().getParentDirectory();
    auto src=root.getSiblingFile("Slicer").getChildFile("reference/tests");
    auto a=src.getChildFile("A-drums.wav"),b=src.getChildFile("B-metal.wav");
    std::printf("Source A %s\nSource B %s\n",a.getFullPathName().toRawUTF8(),b.getFullPathName().toRawUTF8());
    Processor p;simulate(p);
    Rack rack;Input input;rack.fx.factory(0);rack.track[0].route=9;rack.track[1].route=10;
    input.play(rack);check(!rack.monitor&&input.a[0]==0&&input.b[0]==0,"monitor starts disarmed");
    rack.monitor=true;rack.fx.change(Monitor,2);rack.fx.reset();input.play(rack);
    check(input.a[0]==.09375f&&input.b[0]==.125f,"four simulated live inputs into two outputs");
    rack.track[1].route=1;input.play(rack);check(input.a[0]==.03125f&&input.b[0]==.03125f,"mono source choice");
    if(!rack.load(0,a)||!rack.load(1,b)){check(false,"load file pair");return 2;}
    rack.track[1].route=10;rack.restart=true;input.play(rack);
    check(input.b[0]==.125f && rack.track[0].progress>0,"file A and live B run together");
    rack.monitor=false;rack.track[1].route=0;rack.fx.factory(0);rack.fx.change(X,38);rack.fx.change(Y,56);
    TemporaryFile project(root.getChildFile("docs/logs/check.ifsession"));
    TemporaryFile render(root.getChildFile("docs/logs/render.wav"));
    TemporaryFile rec(root.getChildFile("docs/logs/record.wav"));
    check(rack.saveSession(project.getFile()),"write standalone session");
    rack.fx.change(X,91);rack.track[0].loop=false;
    check(rack.openSession(project.getFile())&&rack.track[0].loop&&std::abs(rack.fx.value(X)-38)<.001f&&!rack.monitor,"restore both sources and settings safely");
    auto broken=XmlDocument::parse(project.getFile());broken->setAttribute("lane0Path","missing.wav");broken->writeTo(project.getFile());
    auto original=rack.track[0].clip;check(!rack.openSession(project.getFile())&&original==rack.track[0].clip,"missing source keeps prior session");
    check(rack.protectedFile(a)&&rack.protectedFile(b),"input overwrite guard");
    auto preset=rack.fx.save(false);
    check(p.load(preset.get(),false)&&p.value(X)==rack.fx.value(X)&&p.mapping[Y]==48,"desktop to plug-in preset keeps MIDI mapping");
    p.change(Detail,20);auto back=p.save(false);
    check(rack.fx.load(back.get(),false)&&rack.fx.value(Detail)==20,"plug-in to desktop preset");
    check(Bounce(rack).write(render.getFile()),"offline stereo WAV export");
    auto c=Clip::read(render.getFile());if(!c)return 3;
    check(c->audio.getNumSamples()==153600&&c->rate==48000,"exact duration after latency trim");
    check(rack.recorder.start(rec.getFile(),48000),"start recorder");
    rack.restart=true;input.play(rack,608);rack.recorder.stop();
    auto live=Clip::read(rec.getFile());if(!live)return 4;
    check(live->audio.getNumSamples()==155648&&!rack.recorder.failed,"recorder drains");
    float err=0;for(int j=0;j<153600;j++){
        auto x=c->at(j,false),y=live->at(j+2048,false);
        err=std::max(err,(x+y*(-1)).peak());
    }
    std::printf("Latency-compensated max absolute error %.9f\n",err);
    check(err<.000002f&&c->audio.getMagnitude(0,153600)>.001f,"real-time record matches offline render");
    rack.fx.change(Monitor,3);rack.fx.change(Split,1);rack.fx.change(Align,1);
    check(Bounce(rack).write(render.getFile()),"export with split and align bypassed");
    auto dry=Clip::read(render.getFile());float dryError=0;
    if(dry)for(int j=0;j<153600;j++){
        dryError=std::max(dryError,(original->at(j,false)+dry->at(j,false)*(-1)).peak());
    }
    check(dry&&dry->audio.getNumSamples()==153600,"bypassed export duration equals main source");
    check(dry&&dryError<.000002f,"bypassed export reproduces both original channels");
    rack.halt=true;input.play(rack,1);check(!rack.track[0].play&&!rack.track[1].play&&!rack.monitor&&input.a[0]==0,"stop resets both players and processor");
    return errors?1:0;
}
