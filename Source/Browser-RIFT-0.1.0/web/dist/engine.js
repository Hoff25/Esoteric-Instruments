// SPDX-License-Identifier: AGPL-3.0-only
/*
 * Virtualtribe 0.3.1. Browser port of VTM/core/Engine.cpp and Rack.cpp.
 * The owner supplies validated, immutable snapshots (schema 3), row proposals
 * and a 32-entry array of null or {pcm: mono Float32Array, rate, name}.
 *
 * new VTProcessorCore(sampleRate).load(session, bank) starts stopped.
 * update(session) replaces controls and patterns. While playing, only queue()
 * can switch the audible slot. Pass -1 to withdraw a queue. land() toggles
 * a clock restart on the next downbeat. reset() preserves play state, stop()
 * clears all sound, tail() permits two seconds of decay without new events.
 * preview(part) auditions a drum, listen(id) monitors an unedited sample
 * quietly (0 releases it). throwHit(part, enabled=true) arms one delay send.
 * meet(part, localStep, maxBars) returns beats to a coincidence or -1. Zero
 * bars cancels. manual(bool) overrides motion with the current S1 cutoff.
 *
 * Generation, pin checks, recording and Keep/Undo belong to the controller.
 * audition(part,row) runs from the next local step zero for one local cycle.
 * overlay(part,row,startBar,endBar) schedules up to four reply bars in
 * [startBar,endBar). cancelOverlay(true) keeps sounding temporary notes when
 * committing them. Unlike native, mixer edits leave proposals in place.
 * status() returns a fresh snapshot outside render. Bar, master step and
 * local steps are zero-based, -1 before first dispatch. progress is bar phase.
 * render(left,right) fills equal-length float buffers without messaging or
 * creating objects. Only load() recovers from a non-finite signal fault.
 */
(() => {
    'use strict';
    const TAU = 2 * Math.PI, BIAS = Math.tanh(.079);
    const KICK = 0, OPEN = 1, CLOSED = 2, BASS = 3, SNARE = 4, ANSWER = 5, ACCENT = 6;
    const DRUMS = [KICK, OPEN, CLOSED, SNARE], SIXTHS = [6, 12, 3, 8, 4];
    const HAT_HZ = [3127, 4519, 5867, 6931, 8911, 11593];
    const ROOM_TAPS = [1213, 1511, 1789, 2131];
    const LISTEN_SOUND = {first: 0, last: 1000, pitch: 0, gain: 80, fade: 3};
    const quiet = x => Math.abs(x) < 1e-20 ? 0 : x;
    const partOK = i => Number.isInteger(i) && i >= 0 && i < ACCENT;

    // Generate the same twelve fixed 48 kHz factory recordings once per realm.
    let factory;
    function mode(t, f, decay, bend = 0) {
        return Math.sin(TAU * (f*t + bend*(1-Math.exp(-t/.009)))) * Math.exp(-t/decay);
    }
    function brush(t, f, m, index, side) {
        return Math.sin(TAU*f*t + index*Math.sin(TAU*m*t) + side);
    }
    function strike(id, t) {
        const tip = mode(t,2731,.002) + mode(t,4153,.001);
        switch (id) {
        case 1: return mode(t,49,.161,1.58) + .17*tip + .15*mode(t,98,.043,3.16);
        case 5: return Math.tanh(3.9*mode(t,56,.113,2.1) + 1.2*tip
                    + .7*mode(t,169,.071,6.3))*Math.exp(-t/.23);
        case 9: return mode(t,326,.19) + .8*mode(t,493,.164) + .41*mode(t,1073,.059) + .29*tip;
        case 10: return mode(t,1321,.204) + mode(t,1333,.174) + .65*mode(t,3218,.12)
                    + .47*mode(t,5781,.075) + .61*tip;
        case 11: return mode(t,858,.026,-.6) + .82*mode(t,2252,.017) + .61*mode(t,5141,.01);
        case 12: return mode(t,204,.178,.14) + mode(t,453,.103,-.24) + .84*mode(t,741,.059)
                    + .68*mode(t,1256,.034) + .56*tip;
        }
        const side = 2.8*Math.sin(TAU*1277*t + .9*Math.sin(TAU*3181*t));
        const air = brush(t,6847,723,4.7,side) + brush(t,9271,1493,2.4,side)
                  + brush(t,5783,919,3.1,side);
        switch (id) {
        case 2: return air*Math.exp(-t/.134) + mode(t,7251,.087);
        case 3: return (air + .72*tip)*Math.exp(-t/.021) + mode(t,10911,.011);
        case 4: return mode(t,197,.061,.55) + .49*mode(t,317,.038,.76) + .31*air*Math.exp(-t/.077);
        case 6: return Math.tanh(.92*air + 1.4*Math.sin(TAU*3637*t))*Math.exp(-t/.096);
        case 7: return Math.tanh(air + 2.1*Math.sin(TAU*5887*t))*Math.exp(-t/.014);
        default: return Math.tanh(3*mode(t,171,.086,.89) + 1.2*mode(t,273,.046,1.39)
                         + .64*air*Math.exp(-t/.062))*Math.exp(-t/.18);
        }
    }
    function buildFactory() {
        const ms = [930,790,140,480,810,580,105,570,990,1000,190,980];
        const peaks = [.94,.54,.56,.81,.82,.39,.45,.65,.71,.56,.72,.81];
        const views = [null];
        for (let i=0; i<12; ++i) {
            const n = ms[i]*48, pcm = new Float32Array(n);
            let peak = 0;
            for (let j=0; j<n; ++j) {
                const x = strike(i+1,j/48000)*Math.min(1,(n-1-j)/960);
                peak = Math.max(peak,Math.abs(x));
                pcm[j] = x;
            }
            const gain = Math.fround(peaks[i]/peak);
            for (let j=0; j<n; ++j) pcm[j] *= gain;
            views.push({pcm, rate: 48000});
        }
        return views;
    }

    class Slew {
        constructor() { this.delta = 0; this.reset(0); }
        reset(x) { this.target = this.y = x; this.count = 0; }
        tick(x, ramp) {
            if (this.target !== x) {
                this.target = x;
                this.count = ramp;
                this.delta = (x-this.y)/ramp;
            }
            if (this.count) this.y = --this.count ? this.y + this.delta : this.target;
            return this.y;
        }
    }

    // Re-interruptions ramp from the last audible sample, using fixed storage.
    class Voice {
        constructor() { this.last = this.release = this.remaining = 0; }
        clear() { this.last = this.remaining = 0; }
        cut(ramp) { this.release = this.last; this.remaining = ramp; }
        mix(x, ramp) {
            if (this.remaining) x += this.release*(--this.remaining)/ramp;
            return this.last = x;
        }
    }
    class Drum extends Voice {
        constructor(dt) {
            super();
            this.dt = dt;
            this.high = 1-Math.exp(-TAU*1400*dt);
            this.low = 1-Math.exp(-TAU*9400*dt);
            this.metal = 1-Math.exp(-TAU*2500*dt);
            this.age = this.hp = this.lp = this.gain = 0;
            this.part = -1;
        }
        clear() { super.clear(); this.part = -1; }
        cut(ramp) { super.cut(ramp); this.part = -1; }
        hit(id, gain, ramp) {
            this.cut(ramp);
            this.part = id;
            this.gain = gain;
            this.age = this.hp = this.lp = 0;
        }
        tick(level, ramp, body) {
            const id = this.part;
            if (id < 0) return this.mix(0,ramp);
            const t = this.age++ * this.dt;
            let v;
            if (id === KICK) {
                const angle = TAU*(51*t + (137*.016)*(1-Math.exp(-t/.016)));
                const fundamental = Math.sin(angle);
                v = .82*fundamental*Math.exp(-t/.104) + .18*Math.sin(TAU*1811*t)*Math.exp(-t/.0013);
                if (body > 0) {
                    const sustain = .36*fundamental*Math.exp(-t/.135)*(1-Math.exp(-t/.020));
                    const punch = (.20*Math.sin(2*angle) + .15*Math.sin(3*angle))
                                 * Math.exp(-t/.095)*(1-Math.exp(-t/.004));
                    v += body*(sustain + punch + .065*Math.sin(7*angle)*Math.exp(-t/.011));
                }
            } else if (id === SNARE) {
                const cycles = 182*t + .72*(1-Math.exp(-t/.008));
                // Rudin-Shapiro excitation is a fixed function of sample age.
                let n = this.age-1;
                n &= n>>>1;
                n ^= n>>>16; n ^= n>>>8; n ^= n>>>4; n ^= n>>>2; n ^= n>>>1;
                const x = (n & 1) ? -1 : 1;
                this.hp += (x-this.hp)*this.high;
                this.lp += (x-this.hp-this.lp)*this.low;
                v = .50*Math.sin(TAU*cycles)*Math.exp(-t/.052)
                  + .21*Math.sin(TAU*1.63*cycles)*Math.exp(-t/.031)
                  + this.lp*Math.min(1,t/.0006)*(.34*Math.exp(-t/.009) + .43*Math.exp(-t/.071));
            } else {
                let x = 0;
                for (let j=0; j<6; ++j) x += Math.sin(TAU*HAT_HZ[j]*t);
                this.hp += (x-this.hp)*this.metal;
                const tau = id === OPEN ? .125 : .019;
                v = .149*(x-this.hp)*(.44*Math.exp(-t/.006) + .56*Math.exp(-t/tau));
            }
            if (t >= (id === CLOSED ? .28 : 1.8)) this.part = -1;
            return this.mix(v*level*this.gain,ramp);
        }
    }

    class Synth extends Voice {
        constructor(rate) {
            super();
            this.rate = rate;
            this.cutoff = new Slew();
            this.resonance = new Slew();
            this.drive = new Slew();
            this.active = false;
            this.phase = this.increment = this.z1 = this.z2 = this.attack = this.end = 0;
            this.knob = -1;
            this.g = 0;
        }
        clear() { super.clear(); this.active = false; }
        cut(ramp) { super.cut(ramp); this.active = false; }
        onset(note, deadline) {
            if (!this.active) this.phase = this.z1 = this.z2 = this.attack = 0;
            this.active = true;
            this.increment = 440*Math.pow(2,(note-69)/12)/this.rate;
            this.end = deadline;
        }
        tick(ramp, level, target, res, drv) {
            const cutoff = this.cutoff.tick(target,ramp);
            const resonance = this.resonance.tick(res,ramp);
            const drive = this.drive.tick(drv,ramp);
            if (!this.active) return this.mix(0,ramp);
            const p = this.phase, step = this.increment;
            let x = 2*p-1;
            if (p < step) {
                const a = p/step - 1;
                x += a*a;
            } else if (p > 1-step) {
                const a = (p-1)/step + 1;
                x -= a*a;
            }
            this.phase += step;
            if (this.phase >= 1) --this.phase;
            // TPT lowpass. Keep prewarping below Nyquist at low browser rates.
            if (this.knob !== cutoff) {
                this.knob = cutoff;
                const freq = Math.min(this.rate*.48, 30*Math.pow(16000/30,cutoff/127));
                this.g = Math.tan(Math.PI*freq*(1/this.rate));
            }
            const g = this.g, k = 1.60-resonance*(1.42/127);
            const bp = (this.z1 + g*(x-this.z2))/(1 + g*(g+k));
            let y = this.z2 + g*bp;
            this.z1 = 2*bp - this.z1;
            this.z2 = 2*y - this.z2;
            if (drive > 0) {
                const amount = drive/127;
                y += amount*(Math.tanh(y*(1 + 6*amount))-y);
            }
            this.attack = Math.min(1,this.attack + 1/ramp);
            return this.mix(.46*y*this.attack*level,ramp);
        }
    }

    class Player extends Voice {
        constructor() {
            super();
            this.pcm = null;
            this.pos = this.end = this.step = this.amp = this.fade = this.age = 0;
        }
        clear() { super.clear(); this.pcm = null; }
        cut(ramp) {
            if (!this.pcm) return;
            this.pcm = null;
            super.cut(this.last ? ramp : 0);
        }
        start(view, gain, sound, rate) {
            if (!view || !view.pcm) return;
            this.pcm = view.pcm;
            const n = this.pcm.length;
            this.pos = Math.floor(n*(sound.first/1000));
            this.end = Math.min(n,Math.ceil(n*sound.last/1000));
            this.step = Math.pow(2,sound.pitch/12)*view.rate/rate;
            this.amp = gain*sound.gain/80;
            this.fade = Math.min(sound.fade*.001*rate,.5*(this.end-this.pos)/this.step);
            this.age = 0;
        }
        tick(ramp) {
            let x = 0;
            if (this.pcm) {
                const pos = this.pos, end = this.end;
                if (pos >= end) this.pcm = null;
                else {
                    const i = Math.floor(pos);
                    const a = this.pcm[i], b = this.pcm[Math.min(i+1,end-1)];
                    const env = this.fade > 0 ? Math.min(1,(this.age+1)/this.fade,
                                                    (end-pos)/(this.step*this.fade)) : 1;
                    x = this.amp*env*(a+(b-a)*(pos-i));
                    ++this.age;
                    this.pos += this.step;
                }
            }
            if (this.remaining) x += (this.release-x)*(--this.remaining)/ramp;
            return this.last = x;
        }
    }

    class Channel {
        constructor(rate) {
            this.rate = rate;
            this.player = new Player();
            this.level = new Slew();
            this.clear();
        }
        clear() {
            this.player.clear();
            this.thrown = false;
            this.knob = -1;
            this.a = this.b = this.g = 0;
        }
        cut(ramp) { this.player.cut(ramp); this.thrown = false; }
        process(sound, x) {
            if (sound.insert !== 1) {
                this.a = this.b = 0;
                if (sound.insert === 0) return x;
                const mix = sound.amount/127;
                return x + mix*(Math.tanh((1+6*mix)*x)-x);
            }
            if (this.knob !== sound.amount) {
                this.knob = sound.amount;
                const hz = Math.min(this.rate*.48,60*Math.pow(2,8*this.knob/127));
                this.g = Math.tan(Math.PI*hz/this.rate);
            }
            const g = this.g;
            const band = (this.a+g*(x-this.b))/(1+g*(g+.64));
            const low = this.b+g*band;
            this.a = quiet(2*band-this.a);
            this.b = quiet(2*low-this.b);
            return low;
        }
    }

    // A read can only see samples written since clear(), even across a wrap.
    class Line {
        constructor(n) { this.data = new Float64Array(n); this.clear(); }
        clear() { this.cursor = this.written = 0; }
        read(lag) {
            if (this.written < lag) return 0;
            const offset = this.cursor-lag;
            return this.data[offset<0 ? offset+this.data.length : offset];
        }
        push(x) {
            this.data[this.cursor] = quiet(x);
            if (++this.cursor === this.data.length) this.cursor = 0;
            if (this.written < this.data.length) ++this.written;
        }
    }
    class Effects {
        constructor(rate) {
            this.left = new Line(6*rate);
            this.right = new Line(6*rate);
            this.lines = ROOM_TAPS.map(n => new Line(Math.floor(n*rate/48000)));
            this.damp = new Float64Array(4);
            this.l = this.r = 0;
            this.clear();
        }
        clear() {
            this.left.clear();
            this.right.clear();
            this.lag = this.next = this.remaining = 0;
            for (let i=0; i<4; ++i) this.lines[i].clear();
            this.damp.fill(0);
        }
        tick(frames, delay, size, room, dry) {
            if (!this.lag) this.lag = frames;
            let a = this.left.read(this.lag), b = this.right.read(this.lag);
            if (!this.remaining && this.lag !== frames) {
                this.next = frames;
                this.remaining = 480;
            }
            if (this.remaining) {
                const fraction = (481-this.remaining)/480;
                a += fraction*(this.left.read(this.next)-a);
                b += fraction*(this.right.read(this.next)-b);
                if (!--this.remaining) this.lag = this.next;
            }
            this.left.push(delay+.52*b);
            this.right.push(.52*a);
            this.l = dry + (.48*a + .09*b);
            this.r = dry + (.48*b + .09*a);
            // Orthogonal Householder feedback over four unequal paths.
            let sum = 0;
            const d = this.damp;
            for (let i=0; i<4; ++i) {
                const line = this.lines[i];
                d[i] = quiet(.66*line.read(line.data.length)+.34*d[i]);
                sum += d[i];
            }
            const feedback = .36+.53*size/127;
            for (let i=0; i<4; ++i) this.lines[i].push(room*.5 + feedback*(d[i]-.5*sum));
            this.l += .31*(d[0]+d[2]-d[3]);
            this.r += .31*(d[1]+d[3]-d[2]);
        }
    }

    // All tracks share one integer timeline. Each output sample advances
    // tempo ticks, each sixteenth spans 150*rate, including exact triplets.
    class Clock {
        constructor() {
            this.next = this.width = this.division = this.source = 0;
            this.local = -1;
            this.length = 16;
            this.gain = 1;
            this.rollStart = this.rollCount = this.rollIndex = 0;
            this.rollAt = Infinity;
            this.rollTemporary = this.temporary = this.throwing = false;
        }
        begin(p, id, at, span) {
            this.next = at;
            this.local = -1;
            this.length = p.length[id];
            this.division = p.division[id];
            this.source = p.sound[id].source;
            this.width = span/6*SIXTHS[this.division];
        }
        changed(p, id) {
            return this.length !== p.length[id] || this.division !== p.division[id];
        }
        advanceRoll() {
            // Round each pulse up from its absolute position, without drift.
            this.rollAt = ++this.rollIndex < this.rollCount
                ? this.rollStart + Math.ceil(this.width*this.rollIndex/this.rollCount) : Infinity;
        }
    }

    function scoreChanged(a, b) {
        for (let i=0; i<ACCENT; ++i) {
            if (a.length[i] !== b.length[i] || a.division[i] !== b.division[i]) return true;
            for (let j=0; j<64; ++j) {
                if (a.steps[i][j] !== b.steps[i][j] || a.pin[i][j] !== b.pin[i][j]) return true;
            }
        }
        for (let j=0; j<64; ++j) {
            if (a.note[j] !== b.note[j] || a.note2[j] !== b.note2[j]
                || a.gate[j] !== b.gate[j] || a.gate2[j] !== b.gate2[j]) return true;
        }
        return false;
    }

    globalThis.VTProcessorCore = class VTProcessorCore {
        constructor(rate = 48000) {
            if (!Number.isInteger(rate) || rate < 8000 || rate > 384000) throw RangeError('Sample rate');
            this.rate = rate;
            this.ramp = Math.floor(rate/500);
            this.dcRate = 1-Math.exp(-TAU*9/rate);
            this.span = 150*rate;
            this.loop = this.span*16;
            if (!factory) factory = buildFactory();
            this.bank = new Array(32).fill(null);
            this.session = this.p = null;
            this.slot = 0;
            this.channels = Array.from({length:6}, () => new Channel(rate));
            this.clocks = Array.from({length:6}, () => new Clock());
            this.kick = new Drum(1/rate);
            this.hat = new Drum(1/rate);
            this.snare = new Drum(1/rate);
            this.synth = new Synth(rate);
            this.answer = new Synth(rate);
            this.voices = [this.kick,this.hat,this.hat,this.synth,this.snare,this.answer];
            this.body = new Slew();
            this.tube = new Slew();
            this.output = new Slew();
            this.outputTarget = this.delayFrames = 0;
            this.monitor = new Player();
            this.effects = new Effects(rate);
            this.replies = Array.from({length:4}, () => ({bar:-1, id:-1, row:null}));
            this.fault = false;
            this.stop();
        }

        load(session, bank) {
            this.session = session;
            this.slot = session.slot;
            this.p = session.patterns[this.slot];
            for (let i=0; i<32; ++i) this.bank[i] = (bank && bank[i]) || null;
            this.fault = false;
            this.stop();
            return this;
        }
        bind(id, view) {
            if (!Number.isInteger(id) || id < 13 || id > 44 || this.bank[id-13] ||
                !view || !view.pcm || !Number.isInteger(view.rate) || view.rate < 8000 ||
                view.rate > 192000 || !view.pcm.length || view.pcm.length > 8*view.rate) return false;
            this.bank[id-13] = view;
            return true;
        }
        _sample(id) { return id < 13 ? factory[id] : this.bank[id-13]; }
        _targets() {
            this.outputTarget = Math.pow(10,this.session.trim/20);
            this.delayFrames = Math.round(this.span*this.p.delaySteps/this.session.tempo);
        }
        _initLevels() {
            const p = this.p;
            this._targets();
            this.tube.reset(1+.055*this.session.tube);
            this.output.reset(this.outputTarget);
            this.body.reset(p.kickBody/127);
            this.synth.cutoff.reset(this._target());
            this.synth.resonance.reset(p.resonance);
            this.synth.drive.reset(p.drive);
            this.answer.cutoff.reset(p.cutoff2);
            this.answer.resonance.reset(p.resonance2);
            this.answer.drive.reset(p.drive2);
            for (let i=0; i<ACCENT; ++i) this.channels[i].level.reset(p.level[i]/127);
        }
        update(session) {
            const old = this.p;
            const changeSlot = !this.playing && session.slot !== this.slot;
            this.session = session;
            if (changeSlot) this._select(session.slot,0);
            this.p = session.patterns[this.slot];
            if (old && scoreChanged(old,this.p)) {
                this.cancelOverlay();
                this.meetPart = -1;
            }
            this._targets();
            for (let i=0; i<ACCENT; ++i) {
                const c = this.clocks[i];
                if (session.mute[i]) {
                    if (!(this.muteMask & (1<<i))) this._cut(i);
                    c.throwing = false;
                    if (i === KICK || i === this.meetPart) this.meetPart = -1;
                }
                if (!this.playing) {
                    if (c.source !== this.p.sound[i].source) this._cut(i);
                    c.begin(this.p,i,0,this.span);
                }
            }
            this._cacheMutes();
        }
        _cacheMutes() {
            this.muteMask = 0;
            for (let i=0; i<ACCENT; ++i) if (this.session.mute[i]) this.muteMask |= 1<<i;
        }
        start() {
            if (!this.session || this.fault || this.playing) return;
            if (this.decay) this.stop();
            this.playing = true;
            this._initLevels();
        }
        stop() {
            this.playing = this.landing = this.latched = this.override = false;
            this.pending = this.step = this.bar = this.meetPart = this.meetStep = -1;
            this.phase = this.nextStep = this.nextEvent = this.meetAt = this.hold = 0;
            this.decay = this.previewMask = this.dcL = this.dcR = 0;
            this.idle = true;
            this.hatRoute = OPEN;
            this.monitor.clear();
            this.effects.clear();
            this.rowPart = this.auditionPart = -1;
            this.row = this.proposal = null;
            this._clearReplies();
            for (let i=0; i<ACCENT; ++i) {
                this.voices[i].clear();
                this.channels[i].clear();
                const c = this.clocks[i];
                c.temporary = c.rollTemporary = c.throwing = false;
                c.rollAt = Infinity;
                if (this.p) c.begin(this.p,i,0,this.span);
            }
            if (this.p) {
                this._cacheMutes();
                this._initLevels();
            }
        }
        reset() {
            const resume = this.playing;
            this.stop();
            this.playing = resume;
        }
        tail() {
            if (!this.session || this.fault) return;
            this.hold = this._target();
            this.playing = this.landing = false;
            this.previewMask = 0;
            this.pending = this.meetPart = -1;
            this.cancelOverlay(true);
            this.decay = 2*this.rate;
        }
        queue(slot) {
            if (slot === -1 || slot === this.slot) this.pending = -1;
            else if (slot === 0 || slot === 1) {
                if (this.playing) {
                    this.cancelOverlay();
                    this.meetPart = -1;
                    this.pending = slot;
                } else if (this.session) this._select(slot,0);
            }
        }
        _select(slot, at) {
            this.cancelOverlay();
            this.slot = slot;
            this.p = this.session.patterns[slot];
            this.pending = this.meetPart = -1;
            this.latched = this.override = false;
            this._targets();
            for (let i=0; i<ACCENT; ++i) {
                this._cut(i,this.playing);
                this.clocks[i].begin(this.p,i,at,this.span);
                this.clocks[i].throwing = false;
            }
        }
        land() {
            if (!this.playing) return;
            this.meetPart = -1;
            this.landing = !this.landing;
        }
        manual(enabled) { this.override = !!enabled; }
        preview(part) {
            if (!this.session || this.decay || !DRUMS.includes(part) || this.session.mute[part]) return false;
            this.previewMask |= 1<<part;
            this.idle = false;
            return true;
        }
        listen(id) {
            if (!this.session || this.decay || !Number.isInteger(id) || id < 0 || id > 44) return false;
            const view = this._sample(id);
            if (id && !view) return false;
            this.monitor.cut(this.ramp);
            if (id) {
                this.monitor.start(view,.08,LISTEN_SOUND,this.rate);
                this.idle = false;
            }
            return true;
        }
        throwHit(part, enabled = true) {
            if (partOK(part)) this.clocks[part].throwing = !!enabled;
        }

        // Only scan when armed. A choked open hat consumes its alignment.
        meet(part, key, bars) {
            if (bars === 0) { this.meetPart = -1; return -1; }
            if (!this.playing || this.pending >= 0 || this.landing || this.auditionPart >= 0 ||
                this.row || this._hasReplies() || !partOK(part) || part === KICK ||
                !Number.isInteger(bars) || bars < 1 || bars > 16) return -1;
            const a = this.clocks[part], k = this.clocks[KICK], p = this.p;
            if (!Number.isInteger(key) || key < 0 || key >= a.length || !p.steps[part][key] ||
                this.session.mute[part] || this.session.mute[KICK] ||
                a.changed(p,part) || k.changed(p,KICK)) return -1;
            const distance = (key-a.local-1+a.length)%a.length;
            const limit = this.phase + bars*this.loop;
            for (let at=a.next+distance*a.width; at<=limit; at+=a.length*a.width) {
                if (at < k.next || (at-k.next)%k.width) continue;
                const pos = (k.local+1+(at-k.next)/k.width)%k.length;
                if (!p.steps[KICK][pos]) continue;
                this.meetPart = part;
                this.meetStep = key;
                this.meetAt = at;
                return (at-this.phase)/(4*this.span);
            }
            return -1;
        }
        _route(id) {
            const align = this.meetPart === id && this.phase >= this.meetAt;
            if (align) this.meetPart = -1;
            const c = this.clocks[id];
            this.channels[id].thrown = c.throwing || align;
            c.throwing = false;
        }
        _hasReplies() {
            for (let i=0; i<4; ++i) if (this.replies[i].row) return true;
            return false;
        }
        _clearReplies() {
            for (let i=0; i<4; ++i) this.replies[i].row = null;
        }
        _releaseRow(keep) {
            if (this.rowPart < 0) return;
            const c = this.clocks[this.rowPart];
            if (keep) c.temporary = c.rollTemporary = false;
            else if (c.temporary) this._cut(this.rowPart);
            else if (c.rollTemporary) c.rollAt = Infinity;
            this.rowPart = -1;
            this.row = null;
        }
        cancelOverlay(keep = false) {
            this._releaseRow(keep);
            this.auditionPart = -1;
            this.proposal = null;
            this._clearReplies();
        }
        audition(part, row) {
            if (this.pending >= 0 || !partOK(part) || !row) return false;
            this.cancelOverlay();
            this.meetPart = -1;
            this.auditionPart = part;
            this.proposal = row;
            return true;
        }
        overlay(part, row, startBar, endBar) {
            if (this.pending >= 0 || !partOK(part) || !row ||
                !Number.isInteger(startBar) || !Number.isInteger(endBar) ||
                startBar <= this.bar || endBar <= startBar || endBar-startBar > 4) return false;
            let free = 0;
            for (let j=0; j<4; ++j) {
                const r = this.replies[j];
                if (!r.row || (r.bar >= startBar && r.bar < endBar)) ++free;
            }
            if (free < endBar-startBar) return false;
            if (this.auditionPart >= 0) this.cancelOverlay();
            this.meetPart = -1;
            for (let j=0; j<4; ++j) {
                const r = this.replies[j];
                if (r.bar >= startBar && r.bar < endBar) r.row = null;
            }
            for (let j=0; j<4 && startBar<endBar; ++j) {
                const r = this.replies[j];
                if (r.row) continue;
                r.bar = startBar++;
                r.id = part;
                r.row = row;
            }
            return true;
        }
        _downbeat(at) {
            ++this.bar;
            if (at && this.pending >= 0) this._select(this.pending,at);
            else {
                if (this.landing) this.cancelOverlay();
                for (let i=0; i<ACCENT; ++i) {
                    const c = this.clocks[i], source = this.p.sound[i].source;
                    const restart = this.landing || c.changed(this.p,i);
                    if (restart || c.source !== source) this._cut(i,true);
                    if (restart) c.begin(this.p,i,at,this.span);
                    else c.source = source;
                }
            }
            this.landing = false;
            if (this.auditionPart >= 0) return;
            this._releaseRow(false);
            for (let j=0; j<4; ++j) {
                const r = this.replies[j];
                if (r.row && r.bar === this.bar) {
                    this.row = r.row;
                    this.rowPart = r.id;
                    r.row = null;
                    break;
                }
            }
        }

        _curve() {
            const lane = this.p.lane;
            let x = this.phase%this.loop/this.span - lane.phase*16;
            x -= 16*Math.floor(x/16);
            const i = Math.floor(x)%16;
            return lane.points[i] + (x-Math.floor(x))*(lane.points[(i+1)%16]-lane.points[i]);
        }
        _target() {
            if (this.decay) return this.hold;
            const p = this.p;
            if (this.override || !this.playing || !p.lane.valid || !p.motion) return p.cutoff;
            return p.motion === 1 ? this._curve() : this.latched ? this.hold : p.cutoff;
        }
        _cut(id, keepPreview = false) {
            this.channels[id].cut(this.ramp);
            const c = this.clocks[id], voice = this.voices[id];
            c.temporary = c.rollTemporary = false;
            c.rollAt = Infinity;
            if (id === BASS || id === ANSWER || voice.part === id) voice.cut(this.ramp);
            if (!keepPreview) this.previewMask &= ~(1<<id);
        }
        _playSynth(id, voice) {
            const p = this.p, c = this.clocks[id], j = c.local;
            const row = this.rowPart === id ? this.row : null;
            if (this.session.mute[id] || !(row ? row.hit[j] : p.steps[id][j])) return;
            const authored = id === BASS ? p.note[j] : p.note2[j];
            const duration = id === BASS ? p.gate[j] : p.gate2[j];
            const note = row ? row.note[j] : authored;
            const gate = row ? row.gate[j] : duration;
            c.temporary = !p.steps[id][j] || note !== authored || gate !== duration;
            if (id === BASS && p.lane.valid) {
                this.hold = this._curve();
                this.latched = true;
            }
            this._route(id);
            voice.onset(note,c.next-c.width + Math.floor(gate*c.width/4));
        }
        _accent(id, strong) {
            return this.p.accent[id] ? 1 + (strong ? .27 : -.70)*(this.p.strength/127) : 1;
        }
        _drums(due) {
            const p = this.p;
            let hit = this.previewMask, first = 0;
            for (let j=0; j<4; ++j) {
                const id = DRUMS[j], c = this.clocks[id], bit = 1<<id;
                if ((due & bit) && !this.session.mute[id] &&
                    (this.rowPart === id ? this.row.hit[c.local] : p.steps[id][c.local])) first |= bit;
                if (this.phase >= c.rollAt) hit |= bit;
            }
            hit |= first;
            if (hit & (1<<CLOSED)) hit &= ~(1<<OPEN);
            for (let j=0; j<4; ++j) {
                const id = DRUMS[j], c = this.clocks[id], bit = 1<<id;
                if (hit & bit) {
                    let gain = c.gain;
                    if (first & bit) {
                        gain = c.gain = this._accent(id,p.steps[ACCENT][this.step]);
                        c.rollStart = c.next-c.width;
                        c.rollCount = p.roll[id] ? p.rollType : 1;
                        c.rollIndex = 0;
                        c.rollTemporary = !p.steps[id][c.local];
                        c.advanceRoll();
                    } else if (this.previewMask & bit) gain = this._accent(id,true);
                    c.temporary = !!((first & bit) || !(this.previewMask & bit)) && c.rollTemporary;
                    const voice = this.voices[id], ch = this.channels[id];
                    if (id === OPEN || id === CLOSED) {
                        this.hatRoute = id;
                        this.channels[id === OPEN ? CLOSED : OPEN].cut(this.ramp);
                    }
                    ch.cut(this.ramp);
                    if (c.source) {
                        voice.cut(this.ramp);
                        ch.player.start(this._sample(c.source),gain,p.sound[id],this.rate);
                    } else voice.hit(id,gain,this.ramp);
                    this._route(id);
                }
                if (this.phase >= c.rollAt) c.advanceRoll();
            }
            this.previewMask = 0;
        }
        _releaseDue() {
            if (this.synth.active && this.phase >= this.synth.end) this._cut(BASS);
            if (this.answer.active && this.phase >= this.answer.end) this._cut(ANSWER);
        }
        _dispatch() {
            if (this.phase >= this.nextStep) {
                this.step = (this.nextStep/this.span)%16;
                if (this.step === 0) this._downbeat(this.nextStep);
                this.nextStep += this.span;
            }
            this._releaseDue();
            let due = 0, next = this.nextStep;
            for (let i=0; i<ACCENT; ++i) {
                const c = this.clocks[i];
                if (this.phase >= c.next) {
                    due |= 1<<i;
                    c.next += c.width;
                    c.local = (c.local+1)%c.length;
                    if (i === this.auditionPart && c.local === 0) {
                        if (this.row) this.cancelOverlay();
                        else {
                            this.row = this.proposal;
                            this.rowPart = i;
                        }
                    }
                }
                next = Math.min(next,c.next);
            }
            if (due & (1<<BASS)) this._playSynth(BASS,this.synth);
            if (due & (1<<ANSWER)) this._playSynth(ANSWER,this.answer);
            this._drums(due);
            if (this.meetPart >= 0 && this.phase >= this.meetAt) this.meetPart = -1;
            // Skip dispatch between exact clock, gate and roll deadlines.
            if (this.synth.active) next = Math.min(next,this.synth.end);
            if (this.answer.active) next = Math.min(next,this.answer.end);
            for (let i=0; i<4; ++i) next = Math.min(next,this.clocks[DRUMS[i]].rollAt);
            this.nextEvent = next;
        }

        _mix() {
            const p = this.p, channels = this.channels, ramp = this.ramp;
            const body = this.body.tick(p.kickBody/127,ramp);
            let dry = 0, delay = 0, room = 0;
            for (let i=0; i<ACCENT; ++i) {
                const ch = channels[i], s = p.sound[i];
                const level = ch.level.tick(p.level[i]/127,ramp);
                let model = 0;
                if (i === KICK) model = this.kick.tick(level,ramp,body);
                else if (i === this.hatRoute) model = this.hat.tick(level,ramp,0);
                else if (i === SNARE) model = this.snare.tick(level,ramp,0);
                else if (i === BASS) model = this.synth.tick(ramp,level,this._target(),p.resonance,p.drive);
                else if (i === ANSWER) model = this.answer.tick(ramp,level,p.cutoff2,p.resonance2,p.drive2);
                const x = ch.process(s,model + level*ch.player.tick(ramp));
                dry += x;
                if (!this.session.mute[i]) {
                    delay += x*(ch.thrown ? 1 : s.delay/127);
                    room += x*(s.room/127);
                }
            }
            dry += Math.max(-.08,Math.min(.08,this.monitor.tick(ramp)));
            this.effects.tick(this.delayFrames,delay,p.size,room,dry);
        }
        render(left, right) {
            const n = left.length;
            if (this.fault || !this.session || (this.idle && !this.playing && !this.decay)) {
                left.fill(0);
                right.fill(0);
                return;
            }
            for (let i=0; i<n; ++i) {
                if (this.playing) {
                    if (this.phase >= this.nextEvent || this.previewMask) this._dispatch();
                } else if (this.decay) this._releaseDue();
                else if (this.previewMask) this._drums(0);
                this._mix();
                const amp = this.tube.tick(1+.055*this.session.tube,this.ramp);
                const trim = this.output.tick(this.outputTarget,this.ramp);
                const l = this.effects.l, r = this.effects.r;
                const a = Math.tanh(l*amp+.079)-BIAS, b = Math.tanh(r*amp+.079)-BIAS;
                this.dcL += (a-this.dcL)*this.dcRate;
                this.dcR += (b-this.dcR)*this.dcRate;
                left[i] = .49*(a-this.dcL)*trim;
                right[i] = .49*(b-this.dcR)*trim;
                if (!Number.isFinite(l) || !Number.isFinite(r) ||
                    !Number.isFinite(left[i]) || !Number.isFinite(right[i])) {
                    this.stop();
                    this.fault = true;
                    left.fill(0,i);
                    right.fill(0,i);
                    return;
                }
                if (this.playing || this.decay) this.phase += this.session.tempo;
                if (this.decay && !--this.decay) {
                    this.stop();
                    left.fill(0,i+1);
                    right.fill(0,i+1);
                    return;
                }
            }
        }
        status() {
            return {
                playing: this.playing, slot: this.slot, bar: this.bar, step: this.step,
                progress: this.bar < 0 ? 0 : Math.min(1,this.phase/this.loop-this.bar),
                local: this.clocks.map(c => c.local),
                pending: this.pending, land: this.landing, fault: this.fault,
                activeSource: this.clocks.map(c => c.source),
                activeLength: this.clocks.map(c => c.length),
                activeDivision: this.clocks.map(c => c.division),
                throwing: this.clocks.map(c => c.throwing),
                meetPart: this.meetPart, meetStep: this.meetPart < 0 ? -1 : this.meetStep,
                meetBeats: this.meetPart < 0 ? -1 : Math.max(0,(this.meetAt-this.phase)/(4*this.span)),
                audition: this.auditionPart, auditionPlaying: this.auditionPart >= 0 && !!this.row,
                effective: this.p ? this._target() : 72
            };
        }
    };
})();
