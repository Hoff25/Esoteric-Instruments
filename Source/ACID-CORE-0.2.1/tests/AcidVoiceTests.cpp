// SPDX-License-Identifier: MIT
#include "AcidVoice.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace ei::acid;
constexpr double pi = 3.14159265358979323846;
void check(bool valid, const char* message) {
    if (!valid) throw std::runtime_error(message);
}
void oscillatorTests(int rate, std::ostream& spectrum) {
    for (const int note : {24,36,69,72}) {
        const double hz = 440 * std::exp2((note - 69) / 12.0);
        Saw saw;
        double prev = 0, first = 0, last = 0;
        int crossings = 0;
        for (int i = 0; i < 2 * rate; ++i) {
            double sample = saw.next(hz / rate);
            if (prev < 0 && sample >= 0) {
                last = i - 1 - prev / (sample - prev);
                if (crossings++ == 0) first = last;
            }
            prev = sample;
        }
        double measured = (crossings - 1) * rate / (last - first);
        check(std::abs(1200 * std::log2(measured / hz)) < 1, "Tuning exceeds one cent");
    }
    constexpr int n = 8192;
    for (int aim : {1000,2000}) {
        const int bin = static_cast<int>(std::lround(static_cast<double>(aim) * n / rate)) | 1;
        const double dt = static_cast<double>(bin) / n;
        const int harmonicCount = static_cast<int>(0.5 / dt);
        double err = 0, rawErr = 0;
        Saw saw;
        std::vector<double> samples(n);
        for (int i = 0; i < n; ++i) {
            const double phase = static_cast<double>((i * bin) % n) / n;
            double ideal = 0;
            for (int h = 1; h <= harmonicCount; ++h)
                ideal -= 2 * std::sin(2*pi*h*phase) / (pi*h);
            samples[i] = saw.next(dt);
            const double residual = samples[i] - ideal;
            const double rawResidual = (2 * phase - 1) - ideal;
            err += residual * residual;
            rawErr += rawResidual * rawResidual;
        }
        const double improvement = 10 * std::log10(rawErr / err);
        std::cout << "Saw rate=" << rate << " Hz=" << dt*rate
                  << " RMS_error_improvement_dB=" << improvement << '\n';
        check(improvement >= 6, "Saw error improvement below 6 dB");
        for (int h = 1; h <= harmonicCount; ++h) {
            double cosine = 0, sine = 0;
            for (int i = 0; i < n; ++i) {
                const double angle = 2*pi*h*dt*i;
                cosine += samples[i]*std::cos(angle);
                sine += samples[i]*std::sin(angle);
            }
            spectrum << rate << ',' << dt*rate << ',' << h << ',' << 2*std::hypot(cosine,sine)/n
                     << ',' << 2/(pi*h) << '\n';
        }
    }
}
void filterTests(int rate) {
    for (double hz : {350.,2000.}) {
        LowPass filter;
        double inPower = 0, outPower = 0;
        for (int i = 0; i < rate * 2; ++i) {
            const double input = 0.01 * std::sin(2*pi*hz*i/rate);
            const double output = filter.next(input,hz/rate,0.707);
            if (i >= rate) { inPower += input*input; outPower += output*output; }
        }
        double db = 10 * std::log10(outPower/inPower);
        std::cout << "Filter rate=" << rate << " Hz=" << hz << " dB=" << db << '\n';
        check(std::abs(db + 3) < 1, "Filter cutoff gain out of range");
    }
}
void envelopeTests(int rate) {
    Voice voice;
    voice.prepare(rate);
    std::vector<float> buf(rate);
    voice.render(buf.data(), 16);
    check(std::all_of(buf.begin(),buf.begin()+16,[](float s){return s == 0;}), "Startup silence");
    voice.noteOn(36);
    const int attack = static_cast<int>(std::lround(rate*0.003));
    voice.render(buf.data(), attack - 1);
    check(voice.amplitude() < 1, "Early attack");
    voice.render(buf.data(), 1);
    check(voice.amplitude() == 1 && voice.filterEnvelope() == 1, "Attack endpoints");
    voice.noteOn(36);
    voice.render(buf.data(), attack);
    check(voice.filterEnvelope() == 1, "Retrigger at peak shortened the attack");
    voice.render(buf.data(), static_cast<std::size_t>(std::lround(rate*0.180)));
    check(std::abs(voice.filterEnvelope() - 0.01) < 0.0001, "Decay endpoint");
    voice.noteOff(36);
    voice.render(buf.data(), 32);
    const auto midRelease = voice.amplitude();
    voice.noteOn(39);
    check(voice.amplitude() == midRelease && midRelease < 1, "Mid-release retrigger continuity");
    voice.render(buf.data(), attack);
    voice.noteOff(36);
    voice.render(buf.data(), 1);
    check(voice.amplitude() == 1, "Stale off released new note");
    voice.noteOff(39);
    const int release = static_cast<int>(std::lround(rate*0.025));
    voice.render(buf.data(), release - 1);
    check(voice.amplitude() > 0, "Early release");
    voice.render(buf.data(), 64);
    check(std::all_of(buf.begin(),buf.begin()+64,[](float s){return s == 0;}), "Release endpoint");
}
void glideTests(int rate) {
    Voice v;
    v.prepare(rate);
    std::vector<float> audio(rate);
    const int duration = static_cast<int>(std::lround(0.045*rate));
    v.noteOn(36);
    v.render(audio.data(),rate/12);
    const double env = v.filterEnvelope();
    v.noteOn(48,1,true);
    v.render(audio.data(),duration-1);
    check(std::abs(v.midiPitch()-(48.0-12.0/duration)) < 1.e-8, "Forward glide slope");
    check(v.filterEnvelope() < env && v.amplitude() == 1, "Overlap restarted envelopes");
    v.render(audio.data(),1);
    check(v.midiPitch()==48, "Glide endpoint sample");
    v.noteOn(36,1,true);
    v.render(audio.data(),duration/2);
    const auto mid = v.midiPitch();
    v.noteOn(55,1,true);
    v.render(audio.data(),1);
    check(std::abs(v.midiPitch()-(mid+(55-mid)/duration)) < 1.e-8, "Mid-glide retarget");
    v.render(audio.data(),duration-1);
    v.noteOn(36,1,true);
    v.render(audio.data(),duration);
    check(v.midiPitch()==36 && v.amplitude()==1,"Return glide");
    v.release();
    v.noteOn(48);
    check(v.midiPitch()==48,"Detached note glided");
    v.noteOn(60,1,true);
    v.render(audio.data(),duration-3);
    v.release();
    v.render(audio.data(),2);
    check(v.midiPitch()<60 && v.amplitude()>0,"Release shortened glide");
    v.render(audio.data(),1);
    check(v.midiPitch()==60 && v.amplitude()>0,"Glide failed to finish during release");
}
// A fixed listening fixture drives the same public voice API as the adapter.
std::vector<float> phrase(int rate, int block) {
    Voice v;
    v.prepare(rate);
    Controls c;
    std::vector<float> audio;
    auto render = [&](int length) {
        const auto start = audio.size();
        audio.resize(start + length);
        for (int i = 0; i < length; i += block) {
            v.setControls(c);
            v.render(nullptr,0);
            v.render(audio.data()+start+i,static_cast<std::size_t>(std::min(block,length-i)));
        }
    };
    render(rate/4);
    for (int pass = 0; pass < 3; ++pass) {
        if (pass == 1) { c.cutoffHz = 650; c.resonanceQ = 2.8f; c.decayMs = 320; }
        if (pass == 2) { c.cutoffHz = 175; c.resonanceQ = c.maxQ; c.envOct = 3.5f; c.decayMs = 95; }
        for (int note : {36,36,39,41,43,39,36,48}) {
            v.noteOn(note);
            render(rate/6);
            v.noteOff(note);
            render(rate/12);
        }
    }
    v.noteOn(36);
    render(rate/4);
    v.noteOn(48,1,true);
    c.cutoffHz = 2200;
    render(rate/2);
    v.noteOn(36,1,true);
    c.cutoffHz = 180;
    render(rate/4);
    v.release();
    render(rate/2);
    check(v.clampHits()==0,"Demo engaged output protection");
    return audio;
}
void accentedSweep(int rate) {
    Voice v;
    v.prepare(rate);
    Controls c;
    c.resonanceQ = Controls::maxQ;
    c.envOct = 4;
    c.decayMs = 1200;
    // At 1/8 maximum level we can reconstruct the unclamped full-level signal.
    // The test fixture applies the sustained accent's cutoff lift and level gain.
    c.level = 0.5f/8;
    constexpr int block = 64;
    std::array<float,block> audio{};
    v.setControls(c);
    for (int i=0; i<rate/100+block; i+=block) v.render(audio.data(),block);
    int hits = 0;
    double peak = 0;
    const int blocks = rate*4/block;
    for (int i=0; i<blocks; ++i) {
        double phase = static_cast<double>(i)/(blocks-1);
        const double cutoff = 40.0*std::pow(140.0,1.0-std::abs(2.0*phase-1.0));
        c.cutoffHz = static_cast<float>(std::sqrt(2.0)*cutoff);
        v.setControls(c);
        if (i%64==0) v.noteOn(24+(i/64)%49);
        v.render(audio.data(),block);
        for (auto sample : audio) {
            double magnitude = std::abs(sample)*8.0*1.35;
            peak = std::max(peak,magnitude);
            if (magnitude > 0.95) ++hits;
        }
    }
    check(v.clampHits()==0,"Insufficient diagnostic headroom");
    std::cout << "Accented sweep Q=" << c.resonanceQ << " level=0.5 rate=" << rate << " samples=" << blocks*block
              << " pre_clamp_peak=" << peak << " clamp_hits=" << hits << '\n';
    check(hits==0,"Accented resonance sweep engaged protection");
}
void boundsTests(int rate) {
    Voice v;
    v.prepare(rate);
    std::array<float,256> data{};
    for (int n = 0; n < 128; ++n) {
        Controls c;
        c.resonanceQ = Controls::maxQ;
        c.envOct = 4;
        c.level = 0.5f;
        c.cutoffHz = (n % 2 == 0) ? 8000.f : 40.f;
        v.setControls(c);
        v.noteOn(n);
        v.render(data.data(), data.size());
        for (float sample : data)
            check(std::isfinite(sample) && std::abs(sample) <= 0.95f, "Stress bound");
    }
    std::cout << "Rapid sweep Q=" << Controls::maxQ << " level=0.5 rate=" << rate << " samples=" << 128*data.size()
              << " clamp_hits=" << v.clampHits() << '\n';
    check(v.clampHits()==0,"Rapid resonance sweep engaged protection");
    Controls muted;
    muted.level = std::numeric_limits<float>::quiet_NaN();
    v.setControls(muted);
    for (int i=0; i < 6; ++i) v.render(data.data(), data.size());
    check(std::all_of(data.begin(),data.end(),[](float s){return s==0;}),"Output mute");
}
void writeWav(const char* path, const std::vector<float>& audio) {
    std::ofstream out(path,std::ios::binary);
    auto integer = [&](uint32_t value, int bytes) {
        for (int i=0; i < bytes; ++i) { out.put(static_cast<char>(value & 255)); value >>= 8; }
    };
    const auto bytes = static_cast<uint32_t>(audio.size()*2);
    out.write("RIFF",4); integer(bytes+36,4); out.write("WAVEfmt ",8);
    integer(16,4); integer(1,2); integer(1,2); integer(48000,4); integer(96000,4);
    integer(2,2); integer(16,2); out.write("data",4); integer(bytes,4);
    for (float sample : audio) integer(static_cast<uint16_t>(std::lround(sample*32767)),2);
    out.close();
    check(out.good(),"WAV write failed");
}

double harmonicLevel(const float* samples, int length, double hz, int rate) {
    double real = 0, imag = 0, weights = 0;
    for (int i = 0; i < length; ++i) {
        const double weight = 0.5 - 0.5 * std::cos(2*pi*i/(length-1));
        const double angle = 2*pi*hz*i/rate;
        real += weight*samples[i]*std::cos(angle);
        imag += weight*samples[i]*std::sin(angle);
        weights += weight;
    }
    return 20*std::log10(2*std::hypot(real,imag)/weights);
}
void resonanceSteps(int rate) {
    // Same note, oscillator phase, cutoff, envelope and output for every Q.
    // One sustained note exposes the resting filter after the opening transient.
    std::vector<float> comparison;
    std::vector<float> matched;
    double referenceEnergy = 0;
    for (const int note : {36,39,41}) {
        const double fundamental = 440*std::exp2((note-69)/12.);
        const double nearest = fundamental*std::round(350./fundamental);
        double previousContrast = 0;
        for (const float q : {Controls::minQ,1.5f,Controls::maxQ}) {
            Voice v;
            v.prepare(rate);
            Controls c;
            c.resonanceQ = q;
            v.setControls(c);
            std::vector<float> samples(rate);
            v.render(samples.data(),rate/50);
            v.noteOn(note);
            const int held = rate*3/4;
            v.render(samples.data(),held);
            v.release();
            v.render(samples.data()+held,samples.size()-held);
            const int count = rate/4;
            const auto* steady = samples.data()+held-count;
            const auto bass = harmonicLevel(steady,count,fundamental,rate);
            const auto peak = harmonicLevel(steady,count,nearest,rate);
            const auto contrast = peak-bass;
            check(std::isfinite(bass) && std::isfinite(peak) && v.clampHits()==0,"Invalid resonance render");
            if (q>Controls::minQ) check(contrast>previousContrast,"Non-increasing resonance contrast");
            previousContrast = contrast;
            std::cout << "Resonance rate=" << rate << " MIDI=" << note << " Q=" << q
                      << " harmonic_hz=" << nearest << " harmonic_dBFS=" << peak
                      << " harmonic_to_fundamental_dB=" << contrast << '\n';
            if (note==36 && rate==48000) {
                comparison.insert(comparison.end(),samples.begin(),samples.end());
                double energy = 0;
                for (double s : samples) energy += s*s;
                if (q==Controls::minQ) referenceEnergy = energy;
                const double gain = std::sqrt(referenceEnergy/energy);
                for (double s : samples) {
                    check(std::abs(s*gain)<0.95,"RMS matching exhausted headroom");
                    matched.push_back(static_cast<float>(s*gain));
                }
            }
        }
    }
    if (!comparison.empty()) {
        comparison.insert(comparison.end(),matched.begin(),matched.end());
        writeWav("resonance-range.wav",comparison);
    }
}
}
int main() {
    try {
        std::ofstream spectrum("acid-saw-harmonics.csv");
        spectrum << "rate_hz,fundamental_hz,harmonic,measured_peak,reference_peak\n";
        for (int rate : {44100,48000,96000}) {
            oscillatorTests(rate,spectrum);
            filterTests(rate);
            resonanceSteps(rate);
            envelopeTests(rate);
            glideTests(rate);
            accentedSweep(rate);
            boundsTests(rate);
            const auto reference = phrase(rate,1);
            for (int block : {32,64,257,512,4096})
                check(phrase(rate,block) == reference, "Partition-dependent voice");
            double peak = 0, power = 0;
            for (float s : reference) {
                check(std::isfinite(s),"Non-finite demo output");
                peak = std::max(peak,std::abs(static_cast<double>(s)));
                power += static_cast<double>(s)*s;
            }
            check(peak > 0.05 && peak < 0.95, "Listening fixture inaudible or clipped");
            std::cout << "Voice PASS rate=" << rate << " peak=" << peak
                      << " RMS=" << std::sqrt(power/reference.size()) << '\n';
            if (rate == 48000) writeWav("acid-core-demo.wav",reference);
        }
        spectrum.close();
        check(spectrum.good(),"Spectral report write failed");
        return 0;
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
