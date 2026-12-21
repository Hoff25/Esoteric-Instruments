// SPDX-License-Identifier: AGPL-3.0-only
#include "Rack.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace emx;
namespace {
#define CHECK(expr) do { if (!(expr)) { std::printf("FAIL line %d: %s\n",__LINE__,#expr); std::exit(1); } } while (false)

struct Rig {
    Rack rack;
    Pattern p;
    int mute[6]{};
    double level[6]{1,1,1,1,1,1}, model[6]{}, l=0, r=0;
    int tempo=1500;
    double tick() {
        rack.mix(p,tempo,mute,level,model,l,r);
        CHECK(std::isfinite(l) && std::isfinite(r));
        return l;
    }
    void silence(int frames) {
        while (frames--) { tick(); CHECK(l==0 && r==0); }
    }
};

void factory() {
    Rig b;
    double energy[12]{};
    b.rack.clearBank();
    for (int id=1; id<=12; ++id) {
        b.rack.reset(48000);
        b.rack.hit(Kick,id,1,Sound{});
        for (int j=0; j<48000; ++j) {
            b.tick();
            CHECK(b.l==b.r && std::abs(b.l)<1);
            energy[id-1] += b.l*b.l;
        }
        CHECK(energy[id-1]>1);
        for (int k=1; k<id; ++k) {
            CHECK(std::strcmp(Rack::name(id),Rack::name(k))!=0);
            CHECK(std::abs(energy[id-1]-energy[k-1])>.001);
        }
        b.silence(1);
    }
    std::puts("12 factory voices and names distinct, bounded and finite");
}

void samples() {
    Rig b;
    Rack& a=b.rack;
    constexpr float pcm[]={-1,0,1,-1};
    CHECK(!a.bind(12,{pcm,4,48000}) && !a.bind(45,{pcm,4,48000}));
    CHECK(!a.bind(13,{nullptr,4,48000}) && !a.bind(13,{pcm,0,48000}));
    CHECK(!a.bind(13,{pcm,4,7999}) && !a.bind(13,{pcm,4,192001}));
    CHECK(!a.bind(13,{pcm,64001,8000}));
    CHECK(a.bind(13,{pcm,4,24000}) && !a.bind(13,{pcm,4,48000}));
    Sound sound;
    sound.source=1; // still pending
    sound.fade=0;
    sound.first=250; sound.last=750;
    sound.gain=40;
    b.level[Kick]=.5;
    a.hit(Kick,13,.5,sound);
    CHECK(b.tick()==0 && b.tick()==.0625 && b.tick()==.125 && b.tick()==.125);
    b.silence(1);
    sound.pitch=12;
    a.hit(Kick,13,1,sound);
    CHECK(b.tick()==0 && b.tick()==.25);
    b.silence(1);
    a.hit(Kick,14,1,sound);
    CHECK(!a.listen(14));
    b.silence(32);

    float held[1024];
    std::fill_n(held,1024,1.f);
    CHECK(a.bind(44,{held,1024,48000}));
    a.reset(48000);
    CHECK(a.listen(44));
    for (int j=0; j<200; ++j) {
        b.tick(); CHECK(b.l>0 && b.l<=.08 && b.l==b.r);
    }
    CHECK(a.listen(44) && b.tick()<=.08);
    CHECK(a.listen(0));
    CHECK(b.tick()>0);
    for (int j=1; j<96; ++j) b.tick();
    b.silence(2);
    a.hit(Open,44,1,Sound{});
    CHECK(b.tick()>0 && b.l<.01);
    for (int j=1; j<160; ++j) b.tick();
    a.cut(Closed);
    CHECK(b.tick()==1);
    a.hit(Closed,0,1,Sound{}); // model chokes a sample
    CHECK(b.tick()>.98 && b.l<1);
    for (int j=1; j<96; ++j) b.tick();
    b.silence(8);
    a.hit(Snare,44,1,Sound{});
    CHECK(a.listen(44));
    CHECK(b.tick()>0);
    a.clearBank();
    CHECK(!a.listen(44));
    b.silence(128);
    CHECK(a.bind(44,{held,1024,44100}));
    a.clearBank();
    std::puts("bank limits, source, pitch, trim, gain, fade, interpolation, release, preview and choke");
}

void routes(int rate) {
    Rig b;
    b.rack.reset(rate);
    b.model[Kick]=.31; b.model[Closed]=.129; b.model[Bass]=-.72;
    b.model[Snare]=.91; b.model[Answer]=-.135;
    const double legacy=.31+.129-.72+.91-.135;
    for (int j=0; j<rate; ++j) { b.tick(); CHECK(b.l==legacy && b.r==legacy); }
    for (auto& x : b.model) x=0;
    b.p.sound[Kick].insert=1;
    b.p.sound[Snare].insert=2;
    b.model[Bass]=.4;
    CHECK(b.tick()==.4);
    b.model[Bass]=0;
    b.model[Snare]=.4;
    CHECK(b.tick()>.4);
    b.model[Snare]=0;
    b.model[Kick]=.4;
    CHECK(b.tick()>0 && b.l<.1);
    b.model[Kick]=0;
    CHECK(b.tick()>0);

    const int d=rate/10;
    b.p=Pattern{};
    b.p.delaySteps=1;
    for (int part : {Bass,Answer,Kick,Snare}) {
        b.rack.reset(rate);
        b.rack.hit(part,0,1,Sound{});
        b.rack.throwHit(part);
        b.model[part]=1;
        CHECK(b.tick()==1 && b.r==1);
        b.rack.hit(part,0,1,Sound{});
        CHECK(b.tick()==1);
        b.model[part]=0;
        b.silence(d-2);
        b.tick();
        CHECK(b.l==.48 && b.r==.09);
        b.silence(d-1);
        b.tick(); CHECK(b.r>b.l && b.l>0);
        b.silence(1);
    }

    b.rack.reset(rate);
    b.p.sound[Open].delay=127;
    b.model[Open]=.5;
    b.model[Kick]=.125;
    CHECK(b.tick()==.625 && b.r==.625);
    b.mute[Open]=1;
    b.model[Kick]=0;
    b.tick(); // release audio from muted row may be dry, never feeds send
    b.model[Open]=0;
    b.silence(d-2);
    CHECK(b.tick()==.24 && b.r==.045);
    b.silence(1);
    b.p.sound[Kick].room=127;
    b.model[Kick]=1;
    CHECK(b.tick()==1 && b.r==1);
    b.model[Kick]=0;
    b.silence(1213*rate/48000-1);
    CHECK(b.tick()>0 && b.r==0);
    CHECK(b.rack.listen(2));
    b.rack.reset(rate);
    b.silence(3*d);
    std::printf("dry parity, inserts, mute, wet stereo returns, throw and reset at %d Hz\n",rate);
}

void longestDelay() {
    Rig b;
    b.tempo=200;
    b.p.delaySteps=8;
    b.p.sound[Answer].delay=127;
    b.model[Answer]=1;
    b.tick();
    b.model[Answer]=0;
    b.silence(288000-1);
    CHECK(b.tick()==.48);
    b.rack.reset(48000);
    b.silence(288001);
    std::puts("six-second tap, wrap and reset");
}
} // namespace

int main() {
    factory();
    samples();
    routes(44100);
    routes(48000);
    longestDelay();
}
