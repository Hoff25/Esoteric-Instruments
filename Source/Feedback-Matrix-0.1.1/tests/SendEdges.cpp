#include "Matrix.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <vector>
using namespace fm;
constexpr int rate=48000, delay=14400, press=9600, release=14400;
int findings=0, faults=0;
void control(bool ok,const char* text) {
    std::cout << (ok?"PASS ":"FAIL ") << text << '\n';
    faults += !ok;
}
Settings setting(bool echo,bool gate,float mix=1) {
    Settings s;
    s.output=.5f; s.patch.feedback=0; s.patch.mix=mix;
    s.patch.echo=echo && gate; s.throwing=!echo && gate;
    return s;
}
void tone(bool echo,bool crest) {
    Matrix changed, open, zero;
    changed.prepare(rate,setting(echo,false));
    open.prepare(rate,setting(echo,true));
    zero.prepare(rate,setting(echo,false,0));
    std::vector<float> wet, always;
    bool dry=true, silent=true;
    for(int n=0;n<release+delay+960;++n) {
        if(n==press || n==release) {
            changed.set(setting(echo,n==press));
            zero.set(setting(echo,n==press,0));
        }
        const float x=.5f*float(std::cos((n-press)*6.283185307179586/960 + (crest?0:1.5707963267948966)));
        const auto d=zero.tick({x,0}), gated=changed.tick({x,0}), ref=open.tick({x,0});
        dry &= d.left==x*.5f;
        silent &= !d.right && !gated.right && !ref.right;
        wet.push_back(gated.left-d.left);
        always.push_back(ref.left-d.left);
    }
    std::cout << (echo?"Echo ":"Throw ") << (crest?"crest":"zero-crossing") << " 50 Hz, x_peak=0.5, Output=.5, Mix=1, feedback=0\n";
    control(dry && silent,"dry matched exactly and right silent");
    for(int n:{press,release}) {
        int at=n+delay;
        auto delta=[](auto& v,int i){return std::abs(v[i]-v[i-1]);};
        float continuous=0, peak=0;
        for(int i=at-480;i<=at+480;++i) {
            continuous=std::max(continuous,delta(always,i));
            peak=std::max(peak,delta(wet,i));
        }
        std::cout << (n==press?"press":"release") << " n="<<n<<" arrives="<<at
            << " wet_pre="<<wet[at-1]<<" wet_post="<<wet[at]<<" wet_step="<<delta(wet,at)
            << " open_step="<<delta(always,at)<<" open_peak_step="<<continuous<<" gated_peak_step="<<peak
            << " ratio="<<peak/continuous<<'\n';
        // Diagnostic flag only. No psychoacoustic audibility claim.
        bool edge=peak>10*continuous;
        std::cout<<(edge?"FAIL ":"PASS ")<<"gated peak sample step <=10x continuously open peak\n";
        findings+=edge;
    }
}
void hits(bool echo,const std::vector<short>& pcm) {
    Matrix fx;
    fx.prepare(rate,setting(echo,false));
    constexpr int start=33600,end=38200;
    auto sample=[&](int n,int channel){ return pcm[n*2+channel]/32768.f; };
    int first=-1;
    double wetEnergy=0,referenceEnergy=0;
    float worst=0, leak=0;
    for(int i=0;i<96000;++i) {
        if(i==start || i==end) fx.set(setting(echo,i==start));
        auto y=fx.tick({sample(i,0),sample(i,1)});
        for(int ch=0;ch<2;++ch) {
            float wet=(ch?y.right:y.left)-.5f*sample(i,ch);
            bool inside=i>=start+delay && i<end+delay;
            float target=inside?.5f*sample(i-delay,ch):0;
            if(wet && first<0) first=i;
            if(!inside) leak=std::max(leak,std::abs(wet));
            wetEnergy+=wet*wet; referenceEnergy+=target*target;
            worst=std::max(worst,std::abs(wet-target));
        }
    }
    std::cout<<(echo?"Echo":"Throw")<<" demo [33600,38200) first="<<first<<" wet_energy_ratio="<<wetEnergy/referenceEnergy
             <<" peak_residual="<<worst<<" off_gate_leak="<<leak<<'\n';
    control(first==48000 && wetEnergy>0 && !leak,"one hit 300 ms later, no leak");
    fx.reset(setting(echo,false));
    float onset=0,other=0;
    for(int i=0;i<31000;++i) {
        if(i==press || i==release) fx.set(setting(echo,i==press));
        const float x=i==press?.5f:i==release?.25f:0;
        const float wet=fx.tick({x,0}).left-.5f*x;
        if(i==press+delay) onset=wet;
        else other=std::max(other,std::abs(wet));
    }
    std::cout<<"single-frame impulse at press wet="<<onset<<" all other wet="<<other<<'\n';
    control(onset==.25f && other==0,"sample on press preserved, hit exactly on release excluded");
}
void reversals(bool echo) {
    // At DC every edge is a crest. The right signal is an isolated, different
    // impulse per opening. Events include a one-frame gate, short reversals,
    // a release by Recall and a gate that spans a delay-ring wrap.
    for (int sr : {8000,44100,48000,96000,384000}) {
        auto s = setting(echo,false);
        s.patch.sync=false; s.patch.milliseconds=20;
        Matrix fx;
        fx.prepare(sr,s);
        const int distance=s.samples(sr);
        const int cap=sr*6+int(std::lround(.005*sr))+1;
        const int cycle=sr/30;
        const int total=(sr==48000?cap+2*cycle:cycle*4);
        std::vector<bool> selected(total);
        std::vector<float> hits(total);
        float previous=0, peakStep=0;
        bool excluded=true, independent=true, present=false;
        Panel panel;
        panel.now=s; panel.mark();
        for (int i=0;i<total;++i) {
            const int pos=i%cycle;
            const bool gate = pos==3 || (pos>=5 && pos<8) || (pos>=10 && pos<cycle/2);
            selected[i]=gate;
            if (gate != (panel.now.patch.echo || panel.now.throwing)) {
                if (gate) {
                    if (echo) panel.now.patch.echo=true; else panel.now.throwing=true;
                    hits[i]=.25f;
                } else if (pos==cycle/2) panel.recall();
                else panel.now.throwing=panel.now.patch.echo=false;
                fx.set(panel.now);
            }
            const float x=gate ? hits[i] : 0;
            const auto v=fx.tick({.5f,x});
            float a=v.left-.25f, b=v.right-.5f*x;
            float target=i>=distance ? .5f*hits[i-distance] : 0;
            independent &= b==target;
            if (i<distance || !selected[i-distance]) excluded &= a==0;
            if (a>.18f) present=true;
            peakStep=std::max(peakStep,std::abs(a-previous)); previous=a;
        }
        std::cout << (echo?"Echo ":"Throw ") << sr << " Hz rapid + recall, peak wet step " << peakStep
                  << ", ring and scratch bytes " << fx.delayBytes() << '\n';
        control(peakStep<=.25f*float(600./sr) && present,"bounded wet changes over rapid reversals and recall");
        control(excluded && independent,"release exclusion and opposite-channel impulse preserved");
        control(fx.delayBytes()<=std::size_t(cap+std::ceil(.005*sr))*sizeof(Frame),"additional storage at most 5 ms stereo");
    }
}
void insideAttack(bool echo) {
    for(bool opening : {true,false}) {
        Matrix fx;
        fx.prepare(rate,setting(echo,false));
        int impulse=opening ? press+48 : release-48;
        float hit=0;
        for(int i=0;i<release+delay+1;++i) {
            if(i==press || i==release) fx.set(setting(echo,i==press));
            // An isolated impulse one millisecond inside a gate edge.
            const float x=i==impulse ? .5f : std::abs(i-impulse)<=2 ? 0.f : .25f;
            const auto v=fx.tick({x,-x});
            if(i==impulse+delay) hit=std::min(v.left-.5f*x,.5f*(-x)-v.right);
        }
        std::cout<<(echo?"Echo ":"Throw ")<<(opening?"opening":"closing")<<" isolated impulse wet "<<hit<<'\n';
        control(hit==.25f,"single-frame attack inside the four-millisecond transition");
    }
}
void phases(bool echo) {
    // Loop over mid-cycle edges as well as crests. Include both signs and
    // different channel phases, with opening/closing times deliberately offset.
    double worst=0;
    for(int freq : {25,50,100,200,440}) {
        const double step=6.283185307179586*freq/rate;
        const double peak=.5*std::sin(.5*step);
        Matrix fx;
        auto settings=setting(echo,false);
        settings.patch.sync=false; settings.patch.milliseconds=20;
        fx.prepare(rate,settings);
        float previous[2]={};
        for(int i=0;i<48000;++i) {
            if(i%541==0 && i) {
                if(echo) settings.patch.echo=!settings.patch.echo;
                else settings.throwing=!settings.throwing;
                fx.set(settings);
            }
            const auto left=.5f*float(std::sin(i*step)),right=.5f*float(std::cos(i*step));
            auto v=fx.tick({left,right});
            float current[] {v.left-.5f*left,v.right-.5f*right};
            for(int j=0;j<2;++j) {
                worst=std::max(worst,std::abs(current[j]-previous[j])/peak);
                previous[j]=current[j];
            }
        }
    }
    std::cout<<(echo?"Echo ":"Throw ")<<"25-440 Hz varied phase peak step ratio "<<worst<<'\n';
    control(worst<=5,"different stereo phases and mid-cycle changes");
}
void overlappingAndKill() {
    Matrix fx, reference;
    Panel p;
    auto& s=p.now;
    s=setting(true,true);
    fx.prepare(rate,s); reference.prepare(rate,s);
    bool same=true, erased=true;
    for(int i=0;i<40000;++i) {
        if(i==625) { s.throwing=true; fx.set(s); }
        if(i==1050) { s.patch.echo=false; fx.set(s); }
        if(i==2460) { s.patch.echo=true; fx.set(s); }
        if(i==3050) { s.throwing=false; fx.set(s); }
        if(i==20000) { p.kill(); fx.set(s); }
        const auto v=fx.tick({.4f,0});
        const auto r=reference.tick({.4f,0});
        if(i<20000) same &= v.left==r.left;
        if(i>=20240) erased &= v.left==.2f;
    }
    control(same && erased,"overlap does not retrigger, Kill erases open send and preserves dry");
    // Tapering selected input must not fade the feedback-only background.
    Matrix against;
    s=setting(false,true); s.patch.feedback=.8f;
    fx.prepare(rate,s); against.prepare(rate,s);
    bool background=true;
    for(int i=0;i<50000;++i) {
        if(i==480) { s.throwing=false; fx.set(s); against.set(s); }
        if(i==delay-400) { s.throwing=true; fx.set(s); }
        if(i==delay+120) { s.throwing=false; fx.set(s); }
        const auto original=against.tick({i==0?.4f:0,0});
        const auto altered=fx.tick({i==0?.4f:0,.35f});
        background &= original.left==altered.left;
    }
    control(background,"other-channel feedback survives repeated throws");
}
int main(int argc,char**argv){
    if(argc!=2) return 2;
    std::ifstream in(argv[1],std::ios::binary);
    std::vector<short> pcm(153600*2);
    in.seekg(44);
    if(!in.read(reinterpret_cast<char*>(pcm.data()),pcm.size()*sizeof(short))) return 3;
    std::cout<<std::setprecision(10)<<"48000 Hz 150 BPM 3/16 no Filter/Drive. Steps in full-scale units. Peak search +/-10 ms.\n";
    for(bool echo:{false,true}) { tone(echo,true); tone(echo,false); hits(echo,pcm); }
    reversals(false); reversals(true); overlappingAndKill();
    for(bool echo:{false,true}) { insideAttack(echo); phases(echo); }
    std::cout<<"edge flags="<<findings<<" control failures="<<faults<<'\n';
    return faults?2:findings?1:0;
}
