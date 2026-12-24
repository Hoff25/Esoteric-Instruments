#pragma once
#include "Processor.h"
#include <thread>
#include <vector>
namespace inter {
struct Clip {
    File file;
    AudioBuffer<float> audio;
    double rate=0;
    using Ptr=std::shared_ptr<const Clip>;
    static Ptr read(const File& f){
        AudioFormatManager codecs;codecs.registerBasicFormats();
        std::unique_ptr<AudioFormatReader> r(codecs.createReaderFor(f));
        if(!r||r->lengthInSamples<1||r->lengthInSamples>48000000||r->sampleRate<=0||!r->numChannels)return {};
        auto c=std::make_shared<Clip>();
        c->file=f;c->rate=r->sampleRate;c->audio.setSize(2,int(r->lengthInSamples));
        if(!r->read(&c->audio,0,c->audio.getNumSamples(),0,true,true))return {};
        if(r->numChannels==1)c->audio.copyFrom(1,0,c->audio,0,0,c->audio.getNumSamples());
        return c;
    }
    Stereo at(double pos,bool loop)const noexcept{
        int i=int(pos),end=audio.getNumSamples();
        if(i<0||i>=end)return {};
        int j=i+1<end?i+1:loop?0:i;
        Stereo a{audio.getSample(0,i),audio.getSample(1,i)},b{audio.getSample(0,j),audio.getSample(1,j)};
        float f=float(pos-i);return a*(1-f)+b*f;
    }
};
struct Source {
    Clip::Ptr clip;
    // 0 file, 1..8 mono devices, 9..12 stereo pairs of active channels.
    std::atomic<int> route{0};
    std::atomic<bool> loop{true},play{false},rewind{false};
    std::atomic<float> progress{0};
    double position=0;
    void assign(Clip::Ptr c){
        clip=std::move(c);position=0;progress=0;play=false;route=0;rewind=false;
    }
    bool fill(float* l,float* r,int n,double sr,const float*const* input,int chans,bool monitor)noexcept{
        int path=route.load();
        if(path){
            int a=path<=8?path-1:2*(path-9),b=path<=8?a:a+1;
            if(monitor&&b<chans&&input&&input[a]&&input[b]){
                std::copy_n(input[a],n,l);std::copy_n(input[b],n,r);return true;
            }
        }else if(clip){
            if(rewind.exchange(false))position=0;
            if(play){
                double inc=clip->rate/sr;
                int total=clip->audio.getNumSamples();bool repeat=loop.load();
                for(int i=0;i<n;++i){
                    auto s=clip->at(position,repeat);l[i]=s.l;r[i]=s.r;position+=inc;
                    if(position>=total){
                        if(repeat)position=std::fmod(position,double(total));
                        else{
                            position=0;play=false;std::fill(l+i+1,l+n,0.f);std::fill(r+i+1,r+n,0.f);break;
                        }
                    }
                }
                progress=float(position/total);return true;
            }
            progress=float(position/clip->audio.getNumSamples());
        }
        std::fill_n(l,n,0.f);std::fill_n(r,n,0.f);return path==0&&bool(clip);
    }
};
inline std::unique_ptr<AudioFormatWriter> waveWriter(const File& dest,double sr){
    auto stream=dest.createOutputStream();
    if(!stream||!stream->openedOk()||!stream->setPosition(0)||stream->truncate().failed())return {};
    std::unique_ptr<OutputStream> target(std::move(stream));
    auto opts=AudioFormatWriterOptions().withSampleRate(sr).withNumChannels(2).withBitsPerSample(24);
    return WavAudioFormat().createWriterFor(target,opts);
}
// Single producer and single consumer. Storage never changes while registered.
class Recorder {
    static constexpr int cap=1<<18;
    std::vector<Stereo> queue=std::vector<Stereo>(cap);
    std::atomic<int> head{0},tail{0};
    std::atomic<bool> running{false};
    std::thread worker;
public:
    std::atomic<bool> failed{false},on{false};
    ~Recorder(){stop();}
    bool start(const File& dest,double sr){
        stop();auto w=waveWriter(dest,sr);if(!w)return false;
        failed=false;head=tail=0;running=true;
        worker=std::thread([this,writer=std::move(w)]{
            float a[1024],b[1024];const float* v[]={a,b};
            while(running||head!=tail){
                int t=tail.load(),n=std::min(1024,(head.load()-t)&(cap-1));
                if(!n){Thread::sleep(4);continue;}
                for(int j=0;j<n;j++){auto s=queue[(t+j)&(cap-1)];a[j]=s.l;b[j]=s.r;}
                if(!writer->writeFromFloatArrays(v,2,n)){failed=true;on=false;break;}
                tail=(t+n)&(cap-1);
            }
            if(!writer->flush())failed=true;
        });
        on=true;return true;
    }
    void push(const float* l,const float* r,int n)noexcept{
        if(!on.load())return;
        int h=head.load();
        if(n>((tail.load()-h-1)&(cap-1))){failed=true;on=false;return;}
        for(int i=0;i<n;i++)queue[(h+i)&(cap-1)]={l[i],r[i]};
        head=(h+n)&(cap-1);
    }
    void stop(){on=false;running=false;if(worker.joinable())worker.join();}
};
struct Rack final:AudioIODeviceCallback,MidiInputCallback {
    Processor fx{true};Source track[2];
    AudioDeviceManager manager;
    Recorder recorder;
    std::atomic<bool> monitor{false},restart{false},halt{false};
    std::atomic<double> rate{48000};
    std::atomic<int> inputs{0},callbacks{0};
    bool muted=false,attached=false;
    static constexpr int chunk=1024;
    float src[4][chunk]{};
    Rack(){fx.setRateAndBufferSizeDetails(48000,512);fx.prepareToPlay(48000,512);}
    ~Rack()override{
        if(attached){
            manager.removeMidiInputDeviceCallback({},this);manager.removeAudioCallback(this);manager.closeAudioDevice();
        }
        recorder.stop();
    }
    String open(){
        auto error=manager.initialiseWithDefaultDevices(0,2);
        manager.addAudioCallback(this);manager.addMidiInputDeviceCallback({},this);
        attached=true;return error;
    }
    // Change file ownership only after detaching the callback.
    template<typename F> void edit(F fn){
        if(attached)manager.removeAudioCallback(this);
        fn();fx.reset();
        if(attached)manager.addAudioCallback(this);
    }
    bool load(int k,const File& f){
        auto c=Clip::read(f);if(!c)return false;
        edit([&]{track[k].assign(std::move(c));});return true;
    }
    void handleIncomingMidiMessage(MidiInput*,const MidiMessage& m)override{
        if(m.isController())fx.midiCC(m.getControllerNumber(),m.getControllerValue());
    }
    void audioDeviceAboutToStart(AudioIODevice* d)override{
        auto sr=d->getCurrentSampleRate();rate=sr;
        inputs=d->getActiveInputChannels().countNumberOfSetBits();
        fx.setRateAndBufferSizeDetails(sr,d->getCurrentBufferSizeSamples());
        fx.prepareToPlay(sr,d->getCurrentBufferSizeSamples());
    }
    void audioDeviceStopped()override{
        inputs=0;monitor=false;
        if(recorder.on){recorder.on=false;recorder.failed=true;}
        fx.reset();
    }
    void audioDeviceIOCallbackWithContext(const float*const* in,int ni,float*const* out,int no,int n,const AudioIODeviceCallbackContext&)override{
        for(int i=0;i<no;i++)if(out[i])std::fill_n(out[i],n,0.f);
        if(no<2||!out[0]||!out[1])return;
        callbacks++;
        if(restart.exchange(false)){
            for(auto& t:track){t.position=0;t.play=t.route==0&&bool(t.clip);}
            fx.reset();
        }
        if(halt.exchange(false)){
            for(auto& t:track){t.play=false;t.position=0;}monitor=false;fx.reset();
        }
        for(int at=0;at<n;at+=chunk){
            int num=std::min(chunk,n-at);
            const float* ptr[8]{};
            for(int i=0;i<std::min(ni,8);i++)if(in[i])ptr[i]=in[i]+at;
            track[0].fill(src[0],src[1],num,rate,ptr,std::min(ni,8),monitor);
            bool second=track[1].fill(src[2],src[3],num,rate,ptr,std::min(ni,8),monitor);
            auto* l=out[0]+at;auto* r=out[1]+at;
            fx.render(src[0],src[1],second?src[2]:nullptr,second?src[3]:nullptr,l,r,num);
            recorder.push(l,r,num);
            if(muted){std::fill_n(l,num,0.f);std::fill_n(r,num,0.f);}
        }
    }
    bool saveSession(const File& file)const{
        auto x=fx.save();
        for(int i=0;i<2;++i){
            auto& t=track[i];String key="lane"+String(i);
            x->setAttribute(key+"Path",t.clip?t.clip->file.getFullPathName():String{});
            x->setAttribute(key+"Route",int(t.route));x->setAttribute(key+"Loop",bool(t.loop));
        }
        x->setAttribute("session",1);return x->writeTo(file);
    }
    bool openSession(const File& f){
        auto x=XmlDocument::parse(f);if(!x||!x->getBoolAttribute("session"))return false;
        Clip::Ptr clips[2];int route[2];bool loops[2];
        for(int i=0;i<2;++i){
            auto key="lane"+String(i),path=x->getStringAttribute(key+"Path");
            if(path.isNotEmpty()){
                if(!File::isAbsolutePath(path)||path.startsWith("\\\\"))return false;
                clips[i]=Clip::read(File(path));if(!clips[i])return false;
            }
            route[i]=std::clamp(x->getIntAttribute(key+"Route"),0,12);loops[i]=x->getBoolAttribute(key+"Loop");
        }
        if(!fx.load(x.get()))return false;
        edit([&]{
            monitor=false;restart=false;
            for(int i=0;i<2;++i){track[i].assign(clips[i]);track[i].route=route[i];track[i].loop=loops[i];}
        });
        return true;
    }
    bool protectedFile(const File& f)const{
        for(auto& t:track)if(t.clip&&t.clip->file==f)return true;
        return false;
    }
};
// Snapshot the settings on the UI thread. Bounce on a worker, with the exact same
// engine and interpolation as playback. Stop the inputs after the longest pass.
struct Bounce {
    Clip::Ptr clips[2];bool loop[2];double sr;Params p;
    explicit Bounce(const Rack& rack):sr(rack.rate),p(rack.fx.values()){
        for(int k=0;k<2;k++){
            if(!rack.track[k].route)clips[k]=rack.track[k].clip;
            loop[k]=rack.track[k].loop;
        }
    }
    bool write(const File& dest)const{
        ScopedNoDenormals denormals;
        Engine e;e.prepare(sr);e.set(p);int d=e.latency();
        int64 length=0;
        const bool bypass=int(p[Monitor])==3;
        for(int k=0;k<(bypass||p[Split]?1:2);k++)
            if(auto& c=clips[k])length=std::max(length,int64(std::ceil(c->audio.getNumSamples()*sr/c->rate)));
        if(!length||length>650000000)return false;
        TemporaryFile temp(dest);
        auto w=waveWriter(temp.getFile(),sr);if(!w)return false;
        float l[1024],r[1024];const float* v[]={l,r};
        double pos[2]{};
        int64 size=length+d;
        if(p[Align]&&!bypass)size+=d;
        if(p[Room]>0 && int(p[Monitor])==0)size+=int64(sr*12);
        int quiet=0;
        for(int64 j=0;j<size;){
            int n=0;
            while(n<1024&&j<size){
                Stereo sample[2]{};
                // Preserve future lookahead for seamless loops. A reverb tail instead requires a definite input stop.
                for(int k=0;k<2;k++)if(auto* c=clips[k].get()){
                    if(j>=length&&(!loop[k]||p[Room]>0||p[Align]))continue;
                    sample[k]=c->at(pos[k],loop[k]);pos[k]+=c->rate/sr;
                    if(loop[k]&&pos[k]>=c->audio.getNumSamples())pos[k]=std::fmod(pos[k],double(c->audio.getNumSamples()));
                }

                auto o=e.tick(sample[0],sample[1]);
                if(j++<d)continue;
                l[n]=o.l;r[n]=o.r;++n;
                if(j>length+2*d){
                    quiet=o.peak()<.00001f?quiet+1:0;
                    if(quiet>sr*.25){size=j;break;}
                }
            }
            if(n&&!w->writeFromFloatArrays(v,2,n))return false;
        }
        if(!w->flush())return false;
        w.reset();return temp.overwriteTargetFileWithTemporary();
    }
};
}
