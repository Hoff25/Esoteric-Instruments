#include "Core.h"
#include <complex>
#include <stdexcept>
namespace slicer {
PointXY Trace::get(int frame)const{
    if(period<=0 || points.empty())return {frame,0,0};
    frame%=period;
    auto it=std::upper_bound(points.begin(),points.end(),frame,[](int t,const PointXY& p){return t<p.frame;});
    if(it==points.begin())return points.front();
    auto a=*(it-1),b=it!=points.end()?*it:points.front();
    if(it==points.end())b.frame=period;
    float f=float(frame-a.frame)/std::max(1,b.frame-a.frame);
    return {frame,a.x+(b.x-a.x)*f,a.y+(b.y-a.y)*f};
}
namespace {
constexpr double pi=3.14159265358979323846;
constexpr int bins=2048;
using Complex=std::complex<double>;
float amp(Frame v){return std::max(std::abs(v.l),std::abs(v.r));}
double sq(Frame v){return (v.l*v.l+v.r*v.r)*.5;}
Frame mul(Frame a,double gain){return {float(a.l*gain),float(a.r*gain)};}
Frame add(Frame a,Frame b){return {a.l+b.l,a.r+b.r};}
Frame lerp(Frame a,Frame b,double u){return add(mul(a,1-u),mul(b,u));}
double smooth(double t){t=std::clamp(t,0.,1.);return t*t*(3-2*t);}
float ceiling(float x){
    float a=std::abs(x);
    return a<.82f?x:std::copysign(.82f+.179f*std::tanh((a-.82f)/.179f),x);
}
Frame limit(Frame x){return {ceiling(x.l),ceiling(x.r)};}
int leading(const Frame* v,int n){
    int i=0;
    while(i<n && amp(v[i])<.001f)++i;
    return i>96?i-16:0;
}
struct Partial {double hz,weight; Complex l,r;};
struct Modes {
    Partial p[9]{};
    int count=0;
    double rms=0;
};
// Two real channels in one complex FFT. Rank isolated peaks in the first
// sounding window, keeping channel phase so off-centre recordings stay wide.
Modes analyse(const Frame* v,int n){
    std::array<Complex,bins> work{};
    int len=std::min(n,bins);
    if(len<32)return {};
    double total=0;
    for(int i=0;i<len;i++){
        double w=.5-.5*std::cos(2*pi*(i+.5)/len);
        work[i]=Complex(v[i].l,v[i].r)*w;total+=sq(v[i]);
    }
    for(int i=1,j=0;i<bins;i++){
        int bit=bins>>1;
        for(;j&bit;bit>>=1)j^=bit;
        j^=bit;
        if(i<j)std::swap(work[i],work[j]);
    }
    for(int width=2;width<=bins;width*=2){
        Complex step=std::polar(1.,-2*pi/width);
        for(int i=0;i<bins;i+=width){
            Complex w=1;
            for(int j=0;j<width/2;++j){
                auto a=work[i+j],b=w*work[i+j+width/2];
                work[i+j]=a+b;work[i+j+width/2]=a-b;w*=step;
            }
        }
    }
    Modes modes;
    modes.rms=std::sqrt(total/len);
    std::array<double,bins/2> power{};
    for(int i=1;i<bins/2;++i)power[i]=std::norm(work[i])+std::norm(work[bins-i]);
    for(int i=2;i<bins/2-1;++i){
        double e=power[i];if(e<1.e-10||e<=power[i-1]||e<power[i+1])continue;
        int j=modes.count;
        while(j>0 && modes.p[j-1].weight<e)--j;
        if(j>=9)continue;
        for(int k=std::min(8,modes.count);k>j;k--)modes.p[k]=modes.p[k-1];
        auto left=work[i]+std::conj(work[bins-i]),right=(work[i]-std::conj(work[bins-i]))*Complex(0,-1);
        double a=std::log(power[i-1]+1.e-22),b=std::log(e),c=std::log(power[i+1]+1.e-22);
        double offset=std::clamp(.5*(a-c)/(a+c-2*b-1.e-12),-.5,.5);
        modes.p[j]={(i+offset)*rate/bins,e,left/std::sqrt(e),right/std::sqrt(e)};
        if(modes.count<9)++modes.count;
    }
    double sum=0;
    for(int i=0;i<modes.count;++i)sum+=modes.p[i].weight;
    for(int i=0;i<modes.count;++i)modes.p[i].weight=std::sqrt(modes.p[i].weight/sum);
    return modes;
}
// Match modes by prominence and glide between their frequencies in octaves.
// Higher modes shed energy faster. Their changing spacing gives a bent attack.
void excite(Audio& sound,const Modes& a,const Modes& b,double mix,double pitch,double pressure,int full,
            const Trace* trace,int position){
    if(!a.count||!b.count)return;
    for(int i=0;i<std::max(a.count,b.count);++i){
        auto x=a.p[i%a.count],y=b.p[i%b.count];
        if(i>=a.count)x.weight=0;
        if(i>=b.count)y.weight=0;
        double hz=pitch*x.hz*std::pow(y.hz/x.hz,mix);
        if(!trace && (hz<22||hz>rate*.445))continue;
        double level=(1-mix)*x.weight+mix*y.weight;
        if(!trace && level<.006)continue;
        if(std::real(x.l*std::conj(y.l)+x.r*std::conj(y.r))<0){y.l=-y.l;y.r=-y.r;}
        auto l=x.l*(1-mix)+y.l*mix, r=x.r*(1-mix)+y.r*mix;
        double amplitude=level*std::sqrt(4./std::max(.001,std::norm(l)+std::norm(r)));
        double omega=hz*2*pi/rate;
        double bend=(i%2?-1.:1.)*omega*pressure*mix*(1-mix)*(.085+.045*i);
        double decay=std::exp(-(2.85+.22*i)/full);
        double bendDecay=std::exp(-32./(rate*(.024+.003*i)));
        Complex phase=1.;
        double current=amplitude;
        for(int j=0;j<(int)sound.size();j+=32){
            if(trace){
                auto xy=trace->get(position+j);
                hz=pitch*x.hz*std::pow(y.hz/x.hz,xy.x);
                omega=hz*2*pi/rate;
                double ratio=((1.-xy.x)*x.weight+xy.x*y.weight)/std::max(.0001,level);
                amplitude=hz<22||hz>rate*.445?0:std::min(3.,ratio*std::sqrt(2.)*level);
            }
            Complex delta=std::polar(decay,omega+bend);
            bend*=bendDecay;
            double change=(amplitude-current)/32;
            for(int k=j;k<std::min(j+32,(int)sound.size());++k){
                current+=change;
                sound[k].l+=float(current*(l*phase).real());sound[k].r+=float(current*(r*phase).real());
                phase*=delta;
            }
        }
    }
}
Frame readAt(const Frame* v,int n,double t){
    if(t<0||t>=n)return {};
    int i=int(t);
    return lerp(v[i],v[std::min(n-1,i+1)],t-i);
}
// Time and pitch are independent. Launch overlapping frames at fixed output
// intervals. Align the next frame to the previous one using a stereo comparison.
Audio stretch(const Frame* v,int n,int count,int full,double step){
    Audio out(count);
    if(step==1 && n==full){std::copy_n(v,count,out.begin());return out;}
    const int hop=std::clamp(int(n/(5*step)),16,480);
    double previous=0;
    for(int i=0;i<count;i+=hop){
        double from=i*double(n)/full;
        int len=std::min(hop,count-i);
        if(i && len>24 && n>3*hop*step){
            double best=-1e30,corrected=from;
            int search=std::min(156,hop/2);
            for(int offset=-search;offset<=search;offset+=2){
                double at=from+offset;if(at<0||at+len*step>n)continue;
                double dot=0,power=1.e-12;
                for(int k=0;k<len;k+=12){
                    auto a=readAt(v,n,previous+k*step),b=readAt(v,n,at+k*step);
                    dot+=a.l*b.l+a.r*b.r;power+=sq(b);
                }
                double score=dot/std::sqrt(power)-std::abs(offset)*.000015;
                if(score>best){best=score;corrected=at;}
            }
            from=corrected;
        }
        for(int j=0;j<len;j++){
            auto z=readAt(v,n,from+j*step);
            out[i+j]=i?lerp(readAt(v,n,previous+j*step),z,smooth(double(j)/hop)):z;
        }
        previous=from+hop*step;
    }
    return out;
}
// Relative level for the plain-blend comparator. Suppress DC and favour
// presence over deep bass. This is a weighted power proxy, not a LUFS meter.
double weighted(const Frame* v,int n){
    double e=0;
    Frame dc{},low{};
    for(int i=0;i<n;++i){
        dc=lerp(dc,v[i],.005);low=lerp(low,v[i],.20);
        e+=sq(add(lerp(v[i],low,-.58),mul(dc,-1.)));
    }
    return e;
}
struct Voice {
    Shape shape;
    Audio audio;
};
Voice strike(const Frame* a,int na,const Frame* b,int nb,const Hybrid& h,int position){
    int lead=leading(a,na),beg=leading(b,nb);b+=beg;nb-=beg;
    int attack=std::min(na,lead+48*h.attack);
    const int full=std::max(1,int(std::round(double(nb)*h.length*.01)));
    // A dense loop can have at most eight ordinary steps of sustained sound
    // per attack. Single objects can occupy up to 120 seconds.
    int end=std::min(attack+full,h.spill?std::min(rate*120,na*8):na);
    int body=end-attack;
    int join=std::min(body/2,std::max(1,h.join*48));
    int tail=attack+join+int((body-join)*h.tail*.01);
    Voice voice{{lead,attack,attack+join,tail,end},Audio(end)};
    auto& out=voice.audio;
    std::copy_n(a,attack,out.begin());
    if(!body)return voice;
    auto trace=h.moving()?h.trace.get():nullptr;
    auto start=trace?trace->get(position+attack):PointXY{0,h.material*.01f,h.spectrum*.01f};
    double material=start.x,pressure=start.y,ratio=std::exp2(h.pitch/12.);
    auto am=analyse(a+lead,na-lead),bm=analyse(b,nb);
    if(!am.count||!bm.count)pressure=0;
    Audio resonance(body);
    if(pressure>0||trace)excite(resonance,am,bm,material,ratio,pressure,full,trace,position+attack);
    Audio natural;
    if(pressure<1||trace)natural=stretch(b,nb,body,full,ratio);
    double ref=am.rms>.00001?am.rms:bm.rms;
    double naturalGain=std::clamp(ref/std::max(bm.rms,.00001),.12,6.);
    double blend=std::sin(material*pi*.5),retain=std::cos(material*pi*.5);
    double wet=std::sin(pressure*pi*.5),dry=std::cos(pressure*pi*.5);
    int edge=std::min(144,body/3);
    double db=0,dr=0,dw=0,dd=0;
    for(int j=0;j<body;++j){
        int i=attack+j;
        if(trace){
            if(j%32==0){
                auto motion=trace->get(position+i+32);
                double t=motion.x*pi*.5,r=(am.count&&bm.count?motion.y:0.)*pi*.5;
                db=(std::sin(t)-blend)/32;dr=(std::cos(t)-retain)/32;
                dw=(std::sin(r)-wet)/32;dd=(std::cos(r)-dry)/32;
            }
            blend+=db;retain+=dr;wet+=dw;dry+=dd;
        }
        Frame hit=i<na?a[i]:Frame{};
        if(i>=na-96)hit=mul(hit,smooth(double(na-i)/96));
        Frame raw=pressure<1||trace?add(mul(hit,retain),mul(natural[j],blend*naturalGain)):Frame{};
        Frame shaped=add(mul(raw,dry),mul(resonance[j],ref*wet*1.26));
        double t=j<join?smooth(double(j)/join):1.;
        out[i]=limit(mul(lerp(hit,shaped,t),edge?smooth(double(body-1-j)/edge):1.));
    }
    if(h.reverse && tail<end-2){
        int ramp=std::min(144,(end-tail)/3);
        std::reverse(out.begin()+tail,out.end());
        for(int j=0;j<ramp;j++){
            double t=smooth(double(j)/ramp);
            out[tail+j]=lerp(out[end-1-j],out[tail+j],t);
            out[end-1-j]=mul(out[end-1-j],t);
        }
    }
    if(h.compare){
        double target=weighted(out.data(),end);
        double peak=0;
        for(int i=0;i<end;i++){
            if(trace && i%32==0){
                double x=trace->get(position+i).x;
                blend=std::sin(x*pi*.5);retain=std::cos(x*pi*.5);
            }
            int t=i-lead;
            auto plain=add(mul(i<na?a[i]:Frame{},retain),mul(t>=0&&t<nb?b[t]:Frame{},blend));
            out[i]=plain;peak=std::max(peak,double(amp(plain)));
        }
        double gain=std::min(.999/std::max(peak,1.e-9),std::sqrt(target/(weighted(out.data(),end)+1.e-18)));
        for(auto& x:out)x=mul(x,gain);
    }
    return voice;
}
}
namespace {
// Every boundary is an A downbeat. Look back only far enough for live
// releases (the voice cap is eight slot widths). Mix oldest first, including
// the nonlinear ceiling, so splitting the timeline never changes a sample.
void spans(const Mix& m,int64_t start,int frames,Audio& out,std::vector<Shape>* shapes,Audio* warm){
    const auto& p=m.project;auto h=p.hybrid;
    if(m.playbackTrace)h.trace=m.playbackTrace;
    auto& a=p.lane[0];auto& b=p.lane[1];
    const int stride=m.pattern(),period=m.hand();
    const bool looping=shapes==nullptr;
    auto accumulate=[](Frame& dst,Frame v){dst=amp(dst)>0?limit(add(dst,v)):v;};
    int before=h.spill && (looping||warm)?7:0;
    for(int base=-before*stride;base<frames;base+=stride)for(int i=0;i<a.count();++i){
        int id=m.matches[i];if(id<0)continue;
        int at=base+a.cuts[i]-a.cuts.front();
        int na=a.cuts[i+1]-a.cuts[i],nb=b.cuts[id+1]-b.cuts[id];
        if(at<0 && (at+std::min(na*8,120*rate)<=0 || at+na+int(std::ceil(double(nb)*h.length*.01))<=0))continue;
        int phase=int((start%period+at)%period);
        if(phase<0)phase+=period;
        auto v=strike(a.src->data.data()+a.cuts[i],na,b.src->data.data()+b.cuts[id],nb,h,phase);
        if(base==0 && shapes)(*shapes)[i]=v.shape;
        int end=at+v.shape.end;
        if(!looping && at>=0 && end>int(out.size()))out.resize(end);
        if(at<0 && warm && end>int(warm->size()))warm->resize(std::min(frames,end));
        int limitFrame=looping?std::min(end,frames):end;
        for(int k=std::max(0,at);k<limitFrame;++k){
            if(looping || at>=0)accumulate(out[k],v.audio[k-at]);
            if(warm && k<int(warm->size()))accumulate((*warm)[k],v.audio[k-at]);
        }
    }
}
}
Audio loopSpan(const Mix& m,int64_t start,int frames){
    if(!m.project.hybrid.enabled || m.emptyB || frames<=0 || frames%m.pattern() || start%m.pattern())
        throw std::invalid_argument("Expected complete Hybrid passes.");
    Audio out(frames);
    spans(m,start,frames,out,nullptr,nullptr);
    return out;
}
void applyHybrid(Mix& m){
    const auto& p=m.project;auto& h=p.hybrid;
    if(h.attack<0||h.attack>100||h.join<1||h.join>120||h.pitch< -24||h.pitch>24||
       h.tail<0||h.tail>100||h.length<10||h.length>800||h.material<0||h.material>100||
       h.spectrum<0||h.spectrum>100)throw std::runtime_error("Invalid hybrid setting.");
    auto& a=p.lane[0];
    m.shapes.resize(a.count());
    if(h.moving()){
        if(h.trace->period>rate*31 || h.trace->period<4800 || h.trace->points.empty() ||
           h.trace->points.front().frame!=0 || h.trace->points.size()>5000)
            throw std::runtime_error("Invalid motion length.");
        int last=-1;
        for(auto point:h.trace->points){
            if(point.frame<=last||point.frame>=h.trace->period||!(point.x>=0&&point.x<=1&&point.y>=0&&point.y<=1))
                throw std::runtime_error("Invalid motion point.");
            last=point.frame;
        }
        if(h.lockTiming && h.trace->period!=m.pattern()){
            auto fitted=std::make_shared<Trace>();
            fitted->period=m.pattern();
            for(auto pt:h.trace->points){
                pt.frame=std::min(fitted->period-1,int(std::lround(double(pt.frame)*fitted->period/h.trace->period)));
                if(fitted->points.empty() || pt.frame>fitted->points.back().frame)fitted->points.push_back(pt);
            }
            m.playbackTrace=std::move(fitted);
        }
        if(int64_t(m.cycle()/m.pattern())*a.count()>24000)
            throw std::runtime_error("Choose a longer sample for this trace.");
    }
    m.result.assign(m.cycle(),Frame{});
    if(m.drifting()){
        // Build a dry, finite take and a separate warm prefix in one pass.
        spans(m,0,m.cycle(),m.result,&m.shapes,&m.wrap);
        return;
    }
    spans(m,0,m.cycle(),m.result,&m.shapes,nullptr);
    int cycle=m.cycle();
    int extra=std::min(cycle,(int)m.result.size()-cycle);
    m.wrap.assign(m.result.begin(),m.result.begin()+extra);
    for(int j=cycle;j<int(m.result.size());++j){
        auto& f=m.wrap[j%cycle];f=limit(add(f,m.result[j]));
    }
}
}
