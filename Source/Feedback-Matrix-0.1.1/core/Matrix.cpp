#include "Matrix.h"
#include <algorithm>
#include <cmath>

namespace fm {
namespace {
constexpr double pi = 3.14159265358979323846;
float limit(float n, float lo = 0, float hi = 1) noexcept {
    return std::isfinite(n) ? std::clamp(n, lo, hi) : lo;
}
float signal(float n) noexcept { return std::isfinite(n) ? std::clamp(n, -1.f, 1.f) : 0; }
float interpolate(float a, float b, float t) noexcept {
    return t == 1 ? b : (t == 0 ? a : a + (b - a) * t);
}
// Transparent up to 75% of full scale, then monotonically approach unity.
float softLimit(float x) noexcept {
    const auto over = std::abs(x) - .75f;
    return over <= 0 ? x : std::copysign(.75f + over / (1 + 4 * over), x);
}
float flush(float x) noexcept { return std::abs(x) < 1.e-20f ? 0.f : x; }
} // namespace

double Settings::delayMs() const noexcept {
    if (!patch.sync) return std::clamp(patch.milliseconds, 20, 6000);
    return 60000.0 * divisions[std::clamp(patch.division, 0, int(divisions.size())-1)].quarters
           / std::clamp(bpm, 40, 300);
}
int Settings::samples(double rate) const noexcept {
    return int(std::lround(delayMs() * .001 * rate));
}
void Panel::pushEncoder() noexcept {
    const auto ms = now.delayMs();
    auto& p = now.patch;
    p.sync = !p.sync;
    if (!p.sync) {
        p.milliseconds = int(std::lround(ms));
        return;
    }
    double best = 1.e9;
    for (int i = 0; i < int(divisions.size()); ++i) {
        const double error = std::abs(60000 * divisions[i].quarters / now.bpm - ms);
        if (error < best) { best = error; p.division = i; }
    }
}
void Panel::turnEncoder(int delta) noexcept { now.bpm = std::clamp(now.bpm + delta, 40, 300); }
bool Panel::tap(double ms) noexcept {
    const auto elapsed = ms - lastTap;
    const auto hadTap = lastTap >= 0;
    if (hadTap && elapsed < 200) return false;
    lastTap = ms;
    if (!hadTap || elapsed > 1500) return false;
    now.bpm = int(std::lround(60000.0 / elapsed));
    return true;
}
bool Panel::recall() noexcept {
    if (!marked) return false;
    now.patch = saved;
    now.throwing = false;
    return true;
}
void Panel::kill() noexcept {
    now.patch.echo = now.throwing = false;
    ++now.kills;
}

void Matrix::Ramp::aim(float end, int length) noexcept {
    if (length == 0) { value = target = end; left = 0; return; }
    if (target == end) return;
    target = end;
    step = (end - value) / float(length);
    left = length;
}
float Matrix::Ramp::next() noexcept {
    if (left > 0) { value += step; if (--left == 0) value = target; }
    return value;
}
float Matrix::Channel::filtered(float x, float g, float k, float lp, float bp, float hp) noexcept {
    // Trapezoidal state-variable low pass. Damping stays strictly positive.
    const float v1 = (band + g * (x - low)) / (1 + g * (g + k));
    const float v2 = low + g * v1;
    band = flush(2 * v1 - band);
    low = flush(2 * v2 - low);
    const float raw = std::clamp(1 - lp - bp - hp, 0.f, 1.f);
    return raw*x + lp*softLimit(v2) + bp*softLimit(v1) + hp*softLimit(x - k*v1 - v2);
}

void Matrix::prepare(double rate, const Settings& initial) {
    hz = std::isfinite(rate) ? std::clamp(rate, 8000., 384000.) : 48000.;
    tone = float(1 - std::exp(-2 * pi * 3600 / hz));
    fadeLength = int(std::lround(.005 * hz));
    transitionLength = int(std::lround(.012 * hz));
    buffer.resize(std::size_t(std::ceil(6 * hz)) + fadeLength + 1);
    background.resize(std::size_t(std::lround(.004 * hz)));
    reset(initial);
}
void Matrix::reset(const Settings& s) noexcept {
    cursor = valid = transition = fadeLeft = 0;
    captured = recent = 0;
    l = r = {};
    kills = s.kills;
    apply(s, 0);
    heads = {desired, desired, 0};
}
void Matrix::set(const Settings& s) noexcept {
    if (s.kills != kills) { eraseTail(); kills = s.kills; }
    apply(s, fadeLength);
}
void Matrix::apply(const Settings& s, int smoothing) noexcept {
    const auto& p = s.patch;
    desired = s.samples(hz);
    send = p.echo || s.throwing;
    const float freq = limit(p.cutoff, 35, float(hz * .45));
    cutoff.aim(float(std::tan(pi * freq / hz)), smoothing);
    damping.aim(1.7f - 1.52f * limit(p.resonance), smoothing);
    drive.aim(14 * limit(p.drive), smoothing);
    feedback.aim(limit(p.feedback, 0, .96f), smoothing);
    mix.aim(limit(p.mix), smoothing);
    output.aim(limit(s.output), smoothing);
    lowPass.aim(float(p.filter == Filter::low), smoothing);
    bandPass.aim(float(p.filter == Filter::band), smoothing);
    highPass.aim(float(p.filter == Filter::high), smoothing);
    driveOn.aim(float(p.driveOn), smoothing);
    bypass.aim(float(s.bypass), smoothing);
}
void Matrix::eraseTail() noexcept {
    // Temporarily read only the pre-kill history for the 5 ms fade.
    // The shortest delay exceeds that window. New sends have fresh history.
    if (!fadeLeft) { fading = heads; oldValid = valid; fadeLeft = fadeLength; }
    valid = 0;
    captured = recent = 0;
    l.damped = r.damped = 0;
}

float Matrix::window(int position) const noexcept {
    const float t = float(position) / float(background.size());
    return t * t * (3 - 2 * t);
}

void Matrix::finishSend() noexcept {
    // The minimum tap is 20 ms. None of these <=4 ms old frames can
    // have reached a read head. Touch only this gate's selected frames,
    // before looking at the first excluded input. No tail after the gate.
    int ring = cursor;
    for (int i=1; i<=captured; ++i) {
        if (--ring < 0) ring = int(buffer.size())-1;
        if (--recent < 0) recent = int(background.size())-1;
        auto& sample = buffer[std::size_t(ring)];
        const auto base = background[std::size_t(recent)];
        const float gain = window(i);
        if (l.continuous) sample.left = interpolate(base.left, sample.left, gain);
        if (r.continuous) sample.right = interpolate(base.right, sample.right, gain);
    }
    captured = recent = 0;
}
Frame Matrix::read(ReadHeads h, int available) const noexcept {
    auto tap = [&](int distance) {
        if (distance > available) return Frame{};
        int index = cursor - distance;
        if (index < 0) index += int(buffer.size());
        return buffer[std::size_t(index)];
    };
    const auto a = tap(h.a);
    if (h.blend == 0) return a;
    const auto b = tap(h.b);
    return {interpolate(a.left, b.left, h.blend), interpolate(a.right, b.right, h.blend)};
}
Frame Matrix::tick(Frame input) noexcept {
    if (buffer.empty()) return {};
    if (!transition && desired != heads.a) {
        heads.b = desired;
        transition = transitionLength;
    }
    if (transition) {
        heads.blend = 1 - float(--transition) / transitionLength;
        if (!transition) { heads.a = heads.b; heads.blend = 0; }
    }
    const auto delayed = read(heads, valid);
    Frame wet = delayed;
    if (fadeLeft) {
        const auto old = read(fading, oldValid + fadeLength - fadeLeft);
        const float amount = float(--fadeLeft) / fadeLength;
        wet = {old.left * amount, old.right * amount};
    }
    const float g = cutoff.next(), k = damping.next(), amount = drive.next();
    const float fb = feedback.next(), ret = mix.next(), level = output.next();
    const float lp = lowPass.next(), bp = bandPass.next(), hp = highPass.next();
    const float sat = driveOn.next(), dry = bypass.next();
    if (!send && captured) finishSend();
    auto& base = background[std::size_t(recent)];
    auto process = [&](Channel& ch, float x, float history, float echo, float& write, float& prior) {
        x = signal(x);
        const float filtered = ch.filtered(x, g, k, lp, bp, hp);
        const float driven = (1 + amount) * filtered / (1 + amount * std::abs(filtered));
        const float direct = interpolate(filtered, driven, sat);
        ch.damped = flush(ch.damped + tone * (history - ch.damped));
        // A genuine attack from silence must retain its first sample.
        // Taper only a signal already moving slowly relative to its level.
        const bool attack = std::abs(direct) > 4 * std::abs(ch.previous);
        ch.continuous = std::abs(direct - ch.previous) < .25f * std::abs(direct);
        ch.previous = direct;
        const float loop = fb * ch.damped;
        write = softLimit(loop);
        if (send) {
            if (!captured) ch.taperIn = ch.continuous;
            // Also preserve strong attacks just inside either edge. A fresh
            // attack ends the opening taper and stays fixed on a later close.
            if (attack) ch.taperIn = false;
            const float selected = softLimit(direct + loop);
            prior = attack ? selected : write;
            write = ch.taperIn && captured < int(background.size())
                  ? interpolate(prior, selected, window(captured+1)) : selected;
        }
        return signal(interpolate(direct + ret * echo, x, dry) * level);
    };
    auto& slot = buffer[std::size_t(cursor)];
    Frame out {process(l, input.left, delayed.left, wet.left, slot.left, base.left),
               process(r, input.right, delayed.right, wet.right, slot.right, base.right)};
    if (send) {
        if (++recent == int(background.size())) recent = 0;
        if (captured < int(background.size())) ++captured;
    }
    if (++cursor == int(buffer.size())) cursor = 0;
    if (valid < int(buffer.size())) ++valid;
    return out;
}
} // namespace fm
