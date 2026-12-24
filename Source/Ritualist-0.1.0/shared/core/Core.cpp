#include "Core.h"
#include <utility>
#include <stdexcept>

namespace slicer {
namespace {
constexpr int bucket=128;
float magnitude(Frame f) {return std::max(std::abs(f.l),std::abs(f.r));}
double energy(Frame f) {return .5*(double(f.l)*f.l+double(f.r)*f.r);}
float bound(double x) {return (float)std::clamp(x,-1.,32767./32768.);}
}
float Clip::peak(int from,int to) const {
    float a=0;
    while(from<to && from%bucket) a=std::max(a,magnitude(data[from++]));
    for(;from+bucket<=to;from+=bucket)a=std::max(a,peaks[from/bucket]);
    while(from<to)a=std::max(a,magnitude(data[from++]));
    return a;
}
Source convert(std::string path,int originalRate,const float* l,const float* r,int frames){
    if (!l || !r || originalRate<8000 || originalRate>192000 || frames<1 || frames>originalRate*120)
        throw std::runtime_error("Invalid recording.");
    auto c=std::make_shared<Clip>();
    c->path=std::move(path);
    c->originalRate=originalRate;
    for(int i=0;i<frames;i++)if(!std::isfinite(l[i])||!std::isfinite(r[i])||std::abs(l[i])>32||std::abs(r[i])>32)
        throw std::runtime_error("Invalid samples in WAV.");
    double ratio=double(originalRate)/rate;
    c->data.resize(std::max(1,(int)std::round(frames/ratio)));
    if(ratio==1.) {
        for(int i=0;i<frames;i++)c->data[i]={bound(l[i]),bound(r[i])};
    } else {
        // Windowed sinc with a downsampling cutoff. Reuse 1024 fractional phases.
        constexpr int phases=1024;
        const double cut=std::min(1.,1./ratio);
        int half=(int)std::ceil(20/cut);
        std::vector<double> weights((phases+1)*half*2);
        for(int p=0;p<=phases;p++){
            auto w=weights.data()+p*2*half;
            double sum=0;
            for(int j=0;j<2*half;j++){
                double x=(j-half+1-double(p)/phases)*3.14159265358979323846;
                w[j]=(x==0?cut:std::sin(x*cut)/x)*(.42+.5*std::cos(x/half)+.08*std::cos(2*x/half));
                sum+=w[j];
            }
            for(int j=0;j<2*half;j++)w[j]/=sum;
        }
        for(int i=0;i<c->size();i++){
            double pos=i*ratio,L=0,R=0;
            int k=(int)pos;
            auto w=weights.data()+(int)std::round((pos-k)*phases)*2*half;
            for(int j=0;j<half*2;j++){
                int idx=std::clamp(k+j-half+1,0,frames-1);
                L+=w[j]*l[idx]; R+=w[j]*r[idx];
            }
            c->data[i]={bound(L),bound(R)};
        }
    }
    for(int i=0;i<c->size();i+=bucket){
        float a=0;
        for(int j=i;j<std::min(i+bucket,c->size());j++)a=std::max(a,magnitude(c->data[j]));
        c->peaks.push_back(a);
    }
    return c;
}

void Lane::reset(double bpm,bool trim) {
    if(!src || src->size()<1 || grid<0 || grid>9 || !(bpm>=30 && bpm<=300) || (trim && count()<1))throw std::runtime_error("Invalid grid.");
    int a=trim?cuts.front():0,b=trim?cuts.back():src->size();
    cuts={a};
    if(grid==9){cuts.push_back(b);return;}
    if(grid==8) {
        double slow=0,prev=0;
        for(int j=a;j<b;j+=144) {
            double e=0;
            for(int u=j;u<std::min(b,j+144);u++) e+=energy(src->data[u]);
            e=std::sqrt(e/144.);
            if(e>.009 && e>slow*2.35 && e>prev*1.35 && j-cuts.back()>1920 && b-j>240)
                cuts.push_back(j);
            slow=slow*.86+e*.14; prev=e;
        }
    } else {
        double lengths[]={15/bpm,30/bpm,60/bpm,7.5/bpm,.025,.05,.1,.2};
        double stride=lengths[grid]*rate;
        for(int i=1;;i++){
            int pos=a+(int)std::round(i*stride);
            if(pos>=b)break;
            cuts.push_back(pos);
        }
    }
    cuts.push_back(b);
}
void Project::remap(int changed,const std::vector<int>& old) {
    auto& track=lane[changed];
    std::map<int,int> updated;
    for(auto [i,b]:pins){
        int key=changed?b:i;
        if(key<0){updated[i]=b;continue;}
        if(key+1>=(int)old.size())continue;
        int pos=old[key];
        if(pos<track.cuts.front()||pos>=track.cuts.back())continue;
        if(changed)updated[i]=track.index(pos);
        else updated.try_emplace(track.index(pos),b);
    }
    pins.swap(updated);
}
static std::vector<int> measure(const Lane& l,int floor) {
    if(!l.src || l.count()<1 || l.count()>maxSlices || l.cuts.front()<0 || l.cuts.back()>l.src->size())
        throw std::runtime_error("Invalid source or cut range.");
    std::vector<double> levels(l.count(),-999.);
    double low=100,high=-999;
    for(int i=0;i<l.count();i++){
        if(l.cuts[i]<0 || l.cuts[i+1]>l.src->size())throw std::runtime_error("Invalid boundaries.");
        int a=l.cuts[i],b=std::min(l.cuts[i+1],a+2400);
        // The single-hit setting also accepts field recordings with a lead-in.
        if(l.grid==9){
            while(a+1<l.cuts[i+1] && magnitude(l.src->data[a])<.001f)++a;
            b=std::min(l.cuts[i+1],a+2400);
        }
        if(b<=a)throw std::runtime_error("Empty slice.");
        double total=0;
        for(int j=a;j<b;j++)total+=energy(l.src->data[j]);
        double e=total/(b-a);
        if(e<=std::pow(10.,floor/10.))continue;
        double db=levels[i]=10*std::log10(e);
        low=std::min(low,db);high=std::max(high,db);
    }
    std::vector<int> out(l.count());
    for(int i=0;i<l.count();i++)if(levels[i]>-999){
        double strength=(high-low<1e-10)?1.:1.+3.*(levels[i]-low)/(high-low);
        // dB conversion can move an exact half by a few ULPs. Round in the
        // final 1..4 scale so the midpoint between 2 and 3 goes to 2.
        double half=std::floor(strength)+.5;
        if(std::abs(strength-half)<1e-12)strength=half;
        out[i]=(int)std::nearbyint(strength);
    }
    return out;
}
Render render(const Project& p) {
    if(p.fade<0 || p.fade>100 || p.variation<0 || p.variation>1000000)throw std::runtime_error("Invalid mix settings.");
    auto m=std::make_shared<Mix>();
    m->project=p;
    auto& a=p.lane[0];auto& b=p.lane[1];
    for(int k=0;k<2;k++)m->power[k]=measure(p.lane[k],p.floor);
    std::vector<int> pools[5];
    int cursor[5]={};
    for(int j=0;j<b.count();j++)if(auto v=m->power[1][j])pools[v].push_back(j);
    m->emptyB=std::none_of(m->power[1].begin(),m->power[1].end(),[](int v){return v!=0;});
    m->result.resize(a.cuts.back()-a.cuts.front());
    for(int i=0;i<a.count();i++){
        int q=m->power[0][i],best=0,id=-1;
        if(q && !m->emptyB){
            for(int u=1;u<=4;u++)if(!pools[u].empty()&&(!best||std::abs(q-u)<std::abs(q-best)))best=u;
            auto& pool=pools[best];
            id=pool[(cursor[best]++ + p.variation)%pool.size()];
        }
        auto pin=p.pins.find(i);
        if(pin!=p.pins.end() && !m->emptyB) id=pin->second;
        if(id>=b.count()||id< -1)throw std::runtime_error("Invalid B selection.");
        m->matches.push_back(id);
        if(id<0)continue;
        int len=std::min(a.cuts[i+1]-a.cuts[i],b.cuts[id+1]-b.cuts[id]);
        int fade=std::min(len/2,p.fade*48);
        auto dst=m->result.data()+(a.cuts[i]-a.cuts.front());
        auto src=b.src->data.data()+b.cuts[id];
        std::copy_n(src,len,dst);
        for(int z=0;z<fade;z++){
            float g=float(.5-.5*std::cos(3.14159265358979323846*z/fade));
            for(int j:{z,len-1-z}){dst[j].l*=g;dst[j].r*=g;}
        }
    }
    if(p.hybrid.enabled && !m->emptyB)applyHybrid(*m);
    return m;
}
void ballExample(Project& p){
    p.hybrid.enabled=true;
    p.lane[0].grid=9;
    p.lane[0].cuts={std::min(13200,p.lane[0].src->size()-1),p.lane[0].src->size()};
    p.lane[1].grid=6;p.lane[1].reset(p.bpm);
    if(p.lane[1].count()>=15)p.pins[0]=14;
}
}
