// SPDX-License-Identifier: AGPL-3.0-only
#include "Rack.h"
#include <algorithm>
#include <cmath>

namespace emx {
namespace {
constexpr int hz = 48000;
constexpr double pi = 3.14159265358979323846;

// Fixed modal strikes and chirps. No noise generator or live synthesis in
// the sample player. The first Rack constructs the shared read-only PCM.
double strike(int id, double t) noexcept {
    auto mode = [t](double f, double decay, double bend = 0.) {
        return std::sin(2*pi*(f*t + bend*(1-std::exp(-t/.009)))) * std::exp(-t/decay);
    };
    const double tip = mode(2731,.002) + mode(4153,.001);
    if (id == 1) return mode(49,.161,1.58) + .17*tip + .15*mode(98,.043,3.16);
    if (id == 5) return std::tanh(3.9*mode(56,.113,2.1) + 1.2*tip
        + .7*mode(169,.071,6.3))*std::exp(-t/.23);
    if (id >= 9) {
        switch (id) {
        case 9: return mode(326,.19) + .8*mode(493,.164) + .41*mode(1073,.059) + .29*tip;
        case 10: return mode(1321,.204) + mode(1333,.174) + .65*mode(3218,.12)
            + .47*mode(5781,.075) + .61*tip;
        case 11: return mode(858,.026,-.6) + .82*mode(2252,.017) + .61*mode(5141,.01);
        default: return mode(204,.178,.14) + mode(453,.103,-.24) + .84*mode(741,.059)
            + .68*mode(1256,.034) + .56*tip;
        }
    }
    // Moving sidebands give the wire brush and hats a diffuse attack.
    auto brush = [t](double f, double m, double index) {
        return std::sin(2*pi*f*t + index*std::sin(2*pi*m*t)
            + 2.8*std::sin(2*pi*1277*t + .9*std::sin(2*pi*3181*t)));
    };
    const double air = brush(6847,723,4.7) + brush(9271,1493,2.4) + brush(5783,919,3.1);
    switch (id) {
    case 2: return air*std::exp(-t/.134) + mode(7251,.087);
    case 3: return (air + .72*tip)*std::exp(-t/.021) + mode(10911,.011);
    case 4: return mode(197,.061,.55) + .49*mode(317,.038,.76)
        + .31*air*std::exp(-t/.077);
    case 6: return std::tanh(.92*air + 1.4*std::sin(2*pi*3637*t))*std::exp(-t/.096);
    case 7: return std::tanh(air + 2.1*std::sin(2*pi*5887*t))*std::exp(-t/.014);
    default: return std::tanh(3.*mode(171,.086,.89) + 1.2*mode(273,.046,1.39)
        + .64*air*std::exp(-t/.062))*std::exp(-t/.18);
    }
}

struct Factory {
    float pcm[12][hz]{};
    SampleView views[12]{};
    Factory() {
        constexpr int ms[] = {930,790,140,480,810,580,105,570,990,1000,190,980};
        constexpr double peaks[] = {.94,.54,.56,.81,.82,.39,.45,.65,.71,.56,.72,.81};
        for (int i=0; i<12; ++i) {
            const int n = ms[i]*48;
            views[i] = {pcm[i],n,hz};
            double peak = 0;
            for (int j=0; j<n; ++j) {
                const double x = strike(i+1,double(j)/hz)*std::min(1.,(n-1-j)/960.);
                peak = std::max(peak,std::abs(x));
                pcm[i][j] = float(x);
            }
            for (int j=0; j<n; ++j) pcm[i][j] *= float(peaks[i]/peak);
        }
    }
};

struct Player {
    const float* pcm = nullptr;
    int end = 0, age = 0;
    double pos = 0, step = 1, amp = 0, fade = 0;
    double last = 0, release = 0;
    int remaining = 0;

    void cut(int ramp) noexcept {
        if (!pcm) return;
        pcm = nullptr;
        release = last;
        remaining = last ? ramp : 0;
    }
    void start(SampleView view, double gain, const Sound& a, int rate) noexcept {
        if (!view.pcm) return;
        pcm = view.pcm;
        pos = std::floor(view.frames*(a.first/1000.));
        end = std::min(view.frames,int((std::int64_t(view.frames)*a.last+999)/1000));
        step = std::exp2(a.pitch/12.)*view.rate/rate;
        amp = gain*a.gain/80.;
        fade = std::min(a.fade*.001*rate, .5*(end-pos)/step);
        age = 0;
    }
    double tick(int ramp) noexcept {
        double x = 0;
        if (pcm) {
            if (pos >= end) pcm = nullptr;
            else {
                const int i = int(pos);
                const double a = pcm[i], b = pcm[std::min(i+1,end-1)];
                const double env = fade > 0 ? std::min({1.,(age+1)/fade,(end-pos)/(step*fade)}) : 1.;
                x = amp*env*(a+(b-a)*(pos-i));
                ++age;
                pos += step;
            }
        }
        // Crossfade from the last audible value, even on a second interruption.
        if (remaining) x += (release-x)*(--remaining)/ramp;
        return last = x;
    }
};

double quiet(double x) noexcept { return std::abs(x)<1.e-20 ? 0. : x; }

struct Channel {
    Player player;
    bool thrown = false;
    double a = 0, b = 0, g = 0;
    int knob = -1;
    double process(const Sound& sound, int rate, double x) noexcept {
        if (sound.insert != 1) {
            a = b = 0;
            if (sound.insert == 0) return x;
            const double mix = sound.amount/127.;
            return x + mix*(std::tanh((1+6*mix)*x)-x);
        }
        // TPT lowpass with fixed resonance. Amount opens the cutoff.
        if (knob != sound.amount) {
            knob = sound.amount;
            g = std::tan(pi*60*std::exp2(8.*knob/127)/rate);
        }
        const double band = (a+g*(x-b))/(1+g*(g+.64));
        const double low = b+g*band;
        a = quiet(2*band-a);
        b = quiet(2*low-b);
        return low;
    }
};

// A tap can only see frames written since reset. No buffer-sized clear in Stop.
template<int capacity> struct Line {
    double data[capacity]{};
    int cursor = 0, written = 0;
    void clear() noexcept { cursor = written = 0; }
    double read(int lag) const noexcept {
        if (written < lag) return 0;
        const int offset = cursor-lag;
        return data[offset<0 ? offset+capacity : offset];
    }
    void push(double x) noexcept {
        data[cursor] = quiet(x);
        if (++cursor == capacity) cursor = 0;
        if (written<capacity) ++written;
    }
};

struct Echo {
    Line<6*hz> left, right; // 8 sixteenths at 20 BPM
    int lag = 0, next = 0, remaining = 0;
    void clear() noexcept {
        left.clear(); right.clear();
        lag = next = remaining = 0;
    }
    void tick(int frames, double input, double& l, double& r) noexcept {
        if (!lag) lag = frames;
        double a = left.read(lag), b = right.read(lag);
        if (!remaining && lag != frames) {
            next = frames;
            remaining = 480;
        }
        if (remaining) {
            const double fraction = (481-remaining)/480.;
            a += fraction*(left.read(next)-a);
            b += fraction*(right.read(next)-b);
            if (!--remaining) lag = next;
        }
        left.push(input+.52*b);
        right.push(.52*a);
        l += .48*a + .09*b;
        r += .48*b + .09*a;
    }
};

struct Room {
    Line<2400> line[4];
    double damp[4]{};
    void clear() noexcept {
        for (auto& tap : line) tap.clear();
        for (auto& x : damp) x = 0;
    }
    void tick(int rate, int size, double input, double& l, double& r) noexcept {
        // Four unequal paths with orthogonal Householder feedback.
        constexpr int lengths[] = {1213,1511,1789,2131};
        double sum = 0;
        for (int i=0; i<4; ++i) {
            const double x = line[i].read(lengths[i]*rate/hz);
            damp[i] = quiet(.66*x+.34*damp[i]);
            sum += damp[i];
        }
        const double feedback = .36+.53*size/127.;
        for (int i=0; i<4; ++i)
            line[i].push(input*.5+feedback*(damp[i]-.5*sum));
        l += .31*(damp[0]+damp[2]-damp[3]);
        r += .31*(damp[1]+damp[3]-damp[2]);
    }
};
} // namespace

struct Rack::State {
    int rate = hz, ramp = hz/500;
    SampleView bank[userBase+userCount]{};
    Player preview;
    Channel channel[Accent];
    Echo echo;
    Room room;
};

Rack::Rack() : s(std::make_unique<State>()) {
    static const Factory factory;
    for (int i=1; i<userBase; ++i) s->bank[i] = factory.views[i-1];
}
Rack::~Rack() = default;

const char* Rack::name(int id) noexcept {
    constexpr const char* names[] = {"Model","Clean Kick","Clean Wash","Clean Tick","Clean Snare",
        "Drive Kick","Drive Wash","Drive Tick","Drive Snare","Metal Bell","Metal Ride",
        "Metal Rivet","Metal Drum"};
    return id>=0 && id<userBase ? names[id] : "My WAV";
}

void Rack::reset(int rate) noexcept {
    s->rate = rate == 44100 ? 44100 : hz;
    s->ramp = s->rate/500;
    s->preview = {};
    for (auto& c : s->channel) c = {};
    s->echo.clear();
    s->room.clear();
}

void Rack::clearBank() noexcept {
    reset(s->rate);
    for (int i=userBase; i<userBase+userCount; ++i) s->bank[i] = {};
}

bool Rack::bind(int id, SampleView v) noexcept {
    if (id<userBase || id>=userBase+userCount || s->bank[id].pcm || !v.pcm ||
        v.rate<8000 || v.rate>192000 || v.frames<1 || v.frames>8*v.rate) return false;
    s->bank[id] = v;
    return true;
}

bool Rack::listen(int id) noexcept {
    if (id<0 || id>=userBase+userCount || (id && !s->bank[id].pcm)) return false;
    s->preview.cut(s->ramp);
    if (id) s->preview.start(s->bank[id],.08,Sound{},s->rate);
    return true;
}

void Rack::cut(int part) noexcept {
    if (part<0 || part>=Accent) return;
    s->channel[part].player.cut(s->ramp);
    s->channel[part].thrown = false;
}

void Rack::hit(int part, int source, double gain, const Sound& sound) noexcept {
    cut(part);
    if (part<0 || part>=Accent || part==Bass || part==Answer) return;
    if (part==Open || part==Closed) cut(part==Open ? Closed : Open);
    if (source>0 && source<userBase+userCount)
        s->channel[part].player.start(s->bank[source],gain,sound,s->rate);
}

void Rack::throwHit(int part) noexcept {
    if (part>=0 && part<Accent) s->channel[part].thrown = true;
}

void Rack::mix(const Pattern& p, int tempo, const int* mute, const double* levels,
               const double* model, double& left, double& right) noexcept {
    double dry = 0, delay = 0, room = 0;
    for (int i=0; i<Accent; ++i) {
        auto& c = s->channel[i];
        const Sound& sound = p.sound[i];
        const double raw = model[i] + levels[i]*c.player.tick(s->ramp);
        const double x = c.process(sound,s->rate,raw);
        dry += x;
        if (!mute[i]) {
            delay += x*(c.thrown ? 1. : sound.delay/127.);
            room += x*(sound.room/127.);
        }
    }
    left = right = dry + std::clamp(s->preview.tick(s->ramp),-.08,.08);
    s->echo.tick((150*s->rate*p.delaySteps+tempo/2)/tempo,delay,left,right);
    s->room.tick(s->rate,p.size,room,left,right);
}
} // namespace emx
