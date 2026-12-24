#include "Kit.h"
#include <stdexcept>
namespace stamp {
bool Kit::audible(int row)const{
    const auto& t=lane[row];
    return t.sample&&!t.mute&&(t.solo||std::none_of(lane.begin(),lane.end(),[](auto& x){return x.solo;}));
}
int Kit::nearest(double phase)const{
    return int(std::round(std::clamp(phase,0.,1.)*steps()))%steps();
}
void Kit::copyBar(int from,int to){
    if(from<0||to<0||from>=bars||to>=maxBars||from==to)return;
    for(auto& t:lane)std::copy_n(t.hit.begin()+from*width,width,t.hit.begin()+to*width);
    bars=std::max(bars,to+1);
}
int lift(Kit& kit,int row,Source sound){
    if(row<0||row>=rows||!sound||sound->size()<1||sound->size()>32*rate)
        throw std::runtime_error("Choose a loop up to 32 seconds long.");
    slicer::Lane lane;lane.src=std::move(sound);lane.grid=8;
    lane.reset(kit.bpm);
    // Slicer's first cut marks the file start even if the recording begins with a rest.
    // Test its first 40 ms separately. Later onsets come directly from Slicer.
    const auto& audio=lane.src->data;
    int first=-1;
    for(int a=0;a<std::min(1921,int(audio.size()));a+=144){
        double power=0;
        for(int j=a;j<std::min(a+144,int(audio.size()));j++)
            power+=.5*(audio[j].l*audio[j].l+audio[j].r*audio[j].r);
        if(power>144*.009*.009){first=a;break;}
    }
    std::array<float,maxBars*width> strength{};
    for(int i=0;i<lane.count();++i){
        int frame=i?lane.cuts[i]:first;
        if(frame<0)continue;
        int cell=kit.nearest(double(frame)/audio.size());
        for(int j=frame;j<std::min(frame+1200,lane.cuts[i+1]);++j)
            strength[cell]=std::max({strength[cell],std::abs(audio[j].l),std::abs(audio[j].r)});
    }
    float high=0,low=100;
    for(float a:strength)if(a>0){high=std::max(high,a);low=std::min(low,a);}
    if(high==0)throw std::runtime_error("No clear attacks found. Row kept.");
    int hits=0;
    for(int i=0;i<kit.steps();i++){
        auto v=strength[i];
        kit.lane[row].hit[i]=!v?0:(v>=.8f*high&&high>low*1.35f)?2:1;
        hits+=v>0;
    }
    return hits;
}
Audio prepare(const Lane& t){
    if(!t.sample||!t.sample->size())return {};
    auto& data=t.sample->data;
    int a=std::clamp(t.start*48,0,int(data.size())-1);
    int end=t.length?std::min(int(data.size()),a+t.length*48):int(data.size());
    const double ratio=std::exp2(t.pitch/12.);
    const int count=std::min(rate*8,int(std::ceil((end-a)/ratio)));
    Audio shot(count);
    float gain=std::pow(10.f,t.db*.05f);
    // Keep the first transient. Taper the end and any cut-in inside a recording.
    const int ramp=std::min(96,count/4);
    for(int i=0;i<count;++i){
        double pos=std::clamp(t.reverse?end-1-i*ratio:a+i*ratio,double(a),double(end-1));
        int j=int(pos);float f=float(pos-j);
        auto l=data[j],r=data[std::min(j+1,end-1)];
        float env=gain;
        if(ramp){
            if(t.reverse||a)env*=std::min(1.f,float(i+1)/ramp);
            env*=std::min(1.f,float(count-i-1)/ramp);
        }
        shot[i]={env*(l.l+(r.l-l.l)*f),env*(l.r+(r.r-l.r)*f)};
    }
    return shot;
}
Loop mix(const Kit& kit){
    if(kit.bpm<30||kit.bpm>300||kit.bars<1||kit.bars>maxBars)throw std::runtime_error("Invalid grid");
    Loop result;
    result.bpm=kit.bpm;result.bars=kit.bars;
    auto clip=std::make_shared<slicer::Clip>();
    auto& wave=clip->data;
    wave.resize(kit.frames());
    const int size=int(wave.size());
    for(int r=0;r<rows;++r){
        if(!kit.audible(r))continue;
        const auto& t=kit.lane[r];
        if(std::none_of(t.hit.begin(),t.hit.begin()+kit.steps(),[](auto h){return h!=0;}))continue;
        auto sample=prepare(t);
        for(int s=0;s<kit.steps();s++){
            if(!t.hit[s])continue;
            result.pattern[s]=true;
            const int start=kit.boundary(s);
            const int slot=kit.boundary(s+1)-start;
            const int n=kit.tight?std::min(slot,int(sample.size())):int(sample.size());
            const bool cut=n<int(sample.size());
            float velocity=t.hit[s]==2?1.f:.70f;
            int k=start;
            for(int j=0;j<n;++j){
                float scale=velocity;
                if(cut&&j>=n-96)scale*=float(n-1-j)/96;
                wave[k].l+=sample[j].l*scale;
                wave[k].r+=sample[j].r*scale;
                if(++k==size)k=0; // tails from prior cycles continue through step one
            }
        }
    }
    float high=0;
    for(auto f:wave)high=std::max({high,std::abs(f.l),std::abs(f.r)});
    if(high>.96f)result.trim=.96f/high;
    // The preview and Slicer receive the same quantised loop, including the seam.
    for(auto& f:wave){
        f.l=std::round(f.l*result.trim*32768.f)/32768.f;
        f.r=std::round(f.r*result.trim*32768.f)/32768.f;
        result.peak=std::max({result.peak,std::abs(f.l),std::abs(f.r)});
    }
    // Ask Slicer's own default 1/16, -60 dB gate which steps it sees.
    slicer::Project p;p.bpm=kit.bpm;
    for(auto& l:p.lane){l.src=clip;l.reset(p.bpm);}
    auto checked=slicer::render(p);
    if(int(checked->power[0].size())!=kit.steps())throw std::runtime_error("Grid length mismatch");
    for(int i=0;i<kit.steps();++i){
        result.detected[i]=checked->power[0][i]!=0;
        result.hits+=result.pattern[i];
        result.ghosts+=!result.pattern[i]&&result.detected[i];
        result.misses+=result.pattern[i]&&!result.detected[i];
    }
    result.audio=std::shared_ptr<const Audio>(clip,&clip->data);
    return result;
}
}
