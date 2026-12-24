#include "Engine.h"
#include <array>
#include <vector>
#include <complex>

namespace inter {
namespace {
using C=std::complex<float>;
constexpr int maxN=2048;
float mix(float a,float b,float t){return a+(b-a)*t;}
Stereo mix(Stereo a,Stereo b,float t){return a*(1-t)+b*t;}
float clamp(float x){return std::clamp(x,0.f,1.f);}
float gain(float db){return db<=-90?0.f:std::pow(10.f,db*.05f);}
struct FFT {
    int n;
    std::array<int,maxN> rev{};
    C root[maxN/2];float win[maxN];
    explicit FFT(int size):n(size) {
        for(int i=0;i<n;++i){
            for(int j=i,b=n>>1;b;b>>=1,j>>=1)if(j&1)rev[i]+=b;
            win[i]=std::sin(3.14159265358979*(i+.5)/n);
            if(i<n/2)root[i]=std::polar(1.f,float(-6.28318530717959*i/n));
        }
    }
    void fft(C* v,bool inverse=false) const noexcept {
        for(int i=0;i<n;i++)if(i<rev[i])std::swap(v[i],v[rev[i]]);
        for(int h=1;h<n;h*=2)for(int start=0;start<n;start+=2*h){
            for(int i=0;i<h;i++){
                C w=root[i*(n/(2*h))],u=v[start+i],t=v[start+h+i]*(inverse?std::conj(w):w);
                v[start+i]=u+t;v[start+h+i]=u-t;
            }
        }
    }
};
// Pack left and right as real and imaginary parts. Paired bins share a real
// gain. Their combined power measures the two channels without phase cancellation.
struct Spectrum {
    C bin[maxN];double sums[maxN/2+2];float env[maxN/2+1];
    void analyse(const FFT& f,float detail) noexcept {
        f.fft(bin);sums[0]=0;
        int last=f.n/2;
        for(int k=0;k<=last;k++)sums[k+1]=sums[k]+std::norm(bin[k])+std::norm(bin[(f.n-k)%f.n]);
        for(int k=0;k<=last;++k){
            int span=1+int((1-detail)*(1-detail)*(last*.28f+k*.33f));
            int a=std::max(k-span,0),b=std::min(last,k+span)+1;
            env[k]=float(std::sqrt((sums[b]-sums[a])/(b-a)+1.e-14));
        }
    }
    float warp(int k,int last,float ratio) const noexcept {
        if(ratio==1)return 1;
        float pos=k*ratio;
        if(pos>=last+1)return .05f;
        int lo=std::min(last-1,int(pos));
        float e=mix(env[lo],env[lo+1],clamp(pos-lo));
        return std::clamp(e/(env[k]+.00001f),.05f,6.f);
    }
};
struct Band {
    const FFT* f=nullptr;
    int mode=0,n=0,w=0;
    Stereo inA[maxN]{},inB[maxN]{},ola[maxN]{};
    Spectrum a,b;
    float envA=0,envB=0;
    void start(int m,const FFT* plan) noexcept {
        f=plan;n=f->n;mode=m;w=0;envA=envB=0;
        std::fill_n(inA,n,Stereo{});std::fill_n(inB,n,Stereo{});std::fill_n(ola,n,Stereo{});
    }
    void frame(const Params& p) noexcept {
        const float y=p[Y]*.01f,x=p[X]*.01f,c=p[Detail]*.01f,s=p[Sense]*.01f;
        bool weave=mode==Weave||mode==WeaveLL;
        for(int i=0;i<n;i++){
            int j=(w+i)&(n-1);float h=f->win[i];
            a.bin[i]=C(inA[j].l*h,inA[j].r*h);b.bin[i]=C(inB[j].l*h,inB[j].r*h);
        }
        a.analyse(*f,c);b.analyse(*f,c);
        const float ratio=std::exp2(-p[Formant]/12.f),depth=4*y*(1-y);
        for(int k=0;k<=n/2;k++){
            float ea=a.env[k],eb=b.env[k];
            float wa=a.warp(k,n/2,ratio),wb=b.warp(k,n/2,ratio);
            float ga,gb;
            if(weave){
                // Directional masks favour coherent groups of peaks from the carrier.
                float contrast=(ea-eb)/(ea+eb+.00001f);
                float left=clamp(1-y+depth*(.19f+contrast*(.25f+.45f*c)));
                float right=clamp(y+depth*(-.19f+contrast*(.25f+.45f*c)));
                ga=mix(left,right,x);
                gb=1-ga;
                float normalize=(.5f-s)*depth*contrast;
                ga*=1-normalize;gb*=1+normalize;
            }else{
                // Exchange time-varying spectral envelopes, retaining the carrier phase.
                // Keep a directional carrier even at the middle of the vertical travel.
                float towards=y*y,keep=1-towards;
                float lift=mode==Tight?1.5f+(1-s)*2.f:1.f+s*6.f;
                float transfer=depth*(.72f+.24f*c);
                float ca=mix(1.f,std::min(lift,eb/(ea+.00001f)),transfer);
                float cb=mix(1.f,std::min(lift,ea/(eb+.00001f)),transfer);
                ga=mix(keep*ca,towards,x);gb=mix(towards,keep*cb,x);
            }
            ga*=wa;gb*=wb;
            a.bin[k]=a.bin[k]*ga+b.bin[k]*gb;
            if(k>0&&k<n/2)a.bin[n-k]=a.bin[n-k]*ga+b.bin[n-k]*gb;
        }
        f->fft(a.bin,true);
        // Four overlapping sine windows sum to two after analysis and synthesis.
        for(int i=0;i<n;++i){
            int j=(w+i)&(n-1);C z=a.bin[i]*(f->win[i]*(.5f/n));
            ola[j]=ola[j]+Stereo{z.real(),z.imag()};
        }
    }
    Stereo process(Stereo first,Stereo second,const Params& p,Stereo& da,Stereo& db,float release) noexcept {
        da=inA[w];db=inB[w];Stereo z=ola[w];
        inA[w]=first;inB[w]=second;ola[w]={};
        w=(w+1)&(n-1);
        if(w%(n/4)==0)frame(p);
        if(mode==Classic||mode==ClassicLL||mode==Tight){
            envA=std::max(da.peak(),envA*release);
            envB=std::max(db.peak(),envB*release);
            float x=p[X]*.01f,y=p[Y]*.01f;
            float amount=4*y*(1-y);
            if(mode==Tight){
                // Reinforce the carrier's leading edge with its own coherent waveform.
                float attack=std::max(da.peak()/(envA+.0001f),db.peak()/(envB+.0001f));
                float edge=attack*attack*amount*(.25f+.45f*p[Sense]*.01f);
                z=mix(z,mix(da,db,x),edge);
            }else if(p[Detail]<12.f){
                float limit=1+p[Sense]*.06f;
                Stereo am=mix(da*std::min(limit,envB/(envA+.0001f)),db*std::min(limit,envA/(envB+.0001f)),x);
                z=mix(z,am,(1-p[Detail]/12.f)*amount*clamp(1-std::abs(p[Formant])*.5f));
            }
        }
        return z;
    }
};
struct Space {
    struct Line {
        std::vector<float> buffer;
        int w=0;float low=0;
        void init(int n){buffer.assign(n,0.f);low=0;w=0;}
        void clear() noexcept {std::fill(buffer.begin(),buffer.end(),0.f);low=0;w=0;}
        float read(float damp) noexcept {return low+=damp*(buffer[w]-low);}
        void write(float s) noexcept {buffer[w]=s;if(++w==int(buffer.size()))w=0;}
    };
    Line line[8];
    float scale=1;
    void init(double sr){
        const int times[]={1201,1429,1601,1747,1861,2029,2203,2377};
        for(int i=0;i<8;i++)line[i].init(int(std::round(times[i]*sr/48000.)));
        scale=float(48000/sr);
    }
    Stereo run(Stereo in,float size,float damp) noexcept {
        float v[8],sum=0;Stereo out;
        float hi=clamp((1.f-.0095f*damp)*scale),fb=.44f+.0051f*size;
        for(int i=0;i<8;i++){
            v[i]=line[i].read(hi);sum+=v[i];
            (i&1?out.r:out.l)+=v[i]*(i&2?-.31f:.31f);
        }
        // Orthogonal feedback with eight unequal delays.
        for(int i=0;i<8;i++)line[i].write((i&1?in.r:in.l)*(i&4?-.5f:.5f)+fb*(v[i]-.25f*sum));
        return out;
    }
};
}
struct Engine::Data {
    FFT hi{2048},lo{512};
    Band bank[2];
    Space space;
    int current=0,warm=0,fade=0,at=0;
    Stereo history[maxN]{};
    Params target,now;
    bool initial=true;
    float smooth=0,release=0;
    float monitor[4]{};
    void start(int which,int m){bank[which].start(m,m<2?&hi:&lo);}
    void clear(){
        initial=true;current=warm=fade=at=0;
        std::fill_n(history,maxN,Stereo{});
        for(auto& line:space.line)line.clear();
    }
    void set(Params p){
        int m=int(p[Mode]);
        for(int i:{Wet,DryA,DryB,Master})p[i]=gain(p[i]);
        target=p;
        if(initial){
            start(current,m);now=target;initial=false;
            for(int j=0;j<4;j++)monitor[j]=float(j==int(p[Monitor]));
        }
    }
    Stereo tick(Stereo a,Stereo b){
        for(int i=0;i<Count;i++)now[i]+=smooth*(target[i]-now[i]);
        int desired=int(target[Mode]);
        if(!warm&&!fade&&desired!=bank[current].mode){
            start(1-current,desired);warm=delay(desired);
        }
        // Store the original main bus once. Bypass taps it before split or Align.
        auto dry=[&](const Band& band){return history[(at+maxN-band.n)&(maxN-1)];};
        Stereo bypass=dry(bank[current]);
        auto render=[&](Band& band,Stereo& da,Stereo& db){
            Stereo source=mix(a,dry(band),now[Align]);
            if(target[Split]>.5f)
                return band.process({source.l,source.l},{a.r,a.r},now,da,db,release);
            return band.process(source,b,now,da,db,release);
        };
        Stereo da,db,z=render(bank[current],da,db);
        if(warm||fade){
            Stereo aa,bb,u=render(bank[1-current],aa,bb);
            if(warm){if(--warm==0)fade=256;}
            else {
                float f=1-(fade-1)/256.f;
                bypass=mix(bypass,dry(bank[1-current]),f);
                z=mix(z,u,f);da=mix(da,aa,f);db=mix(db,bb,f);
                if(--fade==0)current=1-current;
            }
        }
        history[at]=a;at=(at+1)&(maxN-1);
        Stereo m=z*now[Wet]+da*now[DryA]+db*now[DryB];
        m=m+space.run(m*float(now[Room]*.01f),now[Size],now[Damp]);
        for(int j=0;j<4;j++)monitor[j]+=smooth*(float(j==int(target[Monitor]))-monitor[j]);
        return (m*monitor[0]+da*monitor[1]+db*monitor[2])*now[Master]+bypass*monitor[3];
    }
};
Engine::Engine():data(new Data){}
Engine::~Engine()=default;
void Engine::prepare(double sr){
    data->smooth=float(1-std::exp(-1/(sr*.003)));
    data->release=float(std::exp(-1/(sr*.012)));
    data->space.init(sr);data->clear();
}
void Engine::reset() noexcept{data->clear();}
int Engine::latency() const noexcept{return data->initial?delay(int(data->target[Mode])):data->bank[data->current].n;}
void Engine::set(const Params& p) noexcept{data->set(p);}
Stereo Engine::tick(Stereo a,Stereo b) noexcept{return data->tick(a,b);}
}
