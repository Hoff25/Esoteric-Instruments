#pragma once

#include "Audio.h"
#include "Skin.h"

namespace desktop {
enum Control {
    cutoff, reso, drive, timeKnob, feedback, mix, encoder, output,
    bypass, tap, filter, driveKey, mark, recall, echo, throwKey, kill,
    play, demo, wav, input, startLive, cancel, none
};

class PanelView final : public Component, private Timer {
public:
    static constexpr int width = 1200, height = 738;
    explicit PanelView(bool headless = false) : offline(headless) {
        setOpaque(true);
        setWantsKeyboardFocus(true);
        setSize(width,height);
        open(Clip::demoPath(),true);
        if (!offline) startTimerHz(30);
    }
    ~PanelView() override { stopTimer(); player.close(); }

    static Box area(Control id) {
        if (id<=mix) return {49.f + id * 188.f,172,162,183};
        if (id==encoder) return {830,19,144,127};
        if (id==output) return {1000,19,138,127};
        if (id<=recall) return {51.f+(id-bypass)*188,375,158,68};
        switch (id) {
            case echo:      return {51,474,303,130};
            case throwKey:  return {405,474,390,130};
            case kill:      return {846,474,303,130};
            case play:      return {40,667,114,42};
            case demo:      return {170,667,93,42};
            case wav:       return {273,667,102,42};
            case input:     return {385,667,103,42};
            case startLive: return {876,667,160,42};
            case cancel:    return {1047,667,112,42};
            default:        return {};
        }
    }

    void paint(Graphics& g) override {
        g.fillAll(dark);
        g.addTransform(transform());
        fill(g,{0,0,width,640},rgb(0xff2a2e33),rgb(0xff1d2024));
        for (auto x : {19.f,1181.f}) for (auto y : {18.f,620.f}) screw(g,x,y);
        nameplate(g);
        screen(g);
        dial(g,902,76,34,0,lilac,true,hover==encoder || down==encoder);
        text(g,"PUSH  /  BPM",{838,121,128,26},14,paper);
        dial(g,1069,76,30,controls.now.output,paper,false,hover==output);
        text(g,"OUTPUT",{1000,121,138,26},15,paper);
        for (float y : {158.f,355.f}) {
            g.setColour(rgb(0xff141619)); g.drawHorizontalLine(int(y),45,1155);
            g.setColour(rgb(0xff44494e)); g.drawHorizontalLine(int(y)+1,45,1155);
        }
        for (int i=0; i<=mix; ++i) {
            const auto id = Control(i);
            const auto box = area(id);
            const bool large = id==cutoff || id==feedback;
            dial(g,box.getCentreX(),240,large?48.f:39.f,float(value(id)),large?lilac:paper,
                 false,hover==id || down==id);
            text(g,dialNames[i],box.withY(296).withHeight(24),large?17.f:15.f,paper);
            text(g,readout(id),box.withY(318).withHeight(21),14,large?lilac:grey,Justification::centred,true);
        }
        const auto& s = controls.now;
        const auto& p = s.patch;
        auto button = [&](Control id, String label, bool active, String hint = {}, Colour accent = lilac) {
            keycap(g,area(id),label,hint,active || flash==id,down==id,hover==id,accent,id==recall && controls.marked);
        };
        button(bypass,"BYPASS",s.bypass);
        button(tap,"TAP",false);
        button(filter,"FILTER  " + mode(),p.filter!=fm::Filter::off);
        button(driveKey,"DRIVE",p.driveOn);
        button(mark,"MARK",controls.marked);
        button(recall,"RETURN",false);
        button(echo,"ECHO",p.echo,"LATCH");
        button(throwKey,"THROW",s.throwing,"HOLD");
        button(kill,"KILL",false,"TAIL",coral);
        footer(g);
    }

    void mouseMove(const MouseEvent& e) override {
        auto id = hit(e.position);
        if (hover!=id) {
            hover = id;
            setMouseCursor(id==none ? MouseCursor::NormalCursor
                            : id<=output ? MouseCursor::UpDownResizeCursor : MouseCursor::PointingHandCursor);
            repaint();
        }
    }
    void mouseExit(const MouseEvent&) override { hover = none; repaint(); }
    void mouseDown(const MouseEvent& e) override {
        grabKeyboardFocus();
        down = hit(e.position);
        startValue = value(down);
        dragStart = e.position;
        moved = false;
        if (down<=output) {
            if (down!=encoder && e.getNumberOfClicks()==2) {
                setValue(down,normalised(down,fm::Settings{}));
                startValue = value(down);
            }
            show(dialNames[down], readout(down));
        } else if (down != none) {
            press(down);
        }
        repaint();
    }
    void mouseDrag(const MouseEvent& e) override {
        if (down>output) return;
        const auto delta = (e.position - dragStart) / scale();
        if (!moved && delta.getDistanceFromOrigin() < 3) return;
        moved = true;
        const double factor = e.mods.isShiftDown() ? .15 : 1;
        setValue(down,startValue + (delta.x - delta.y)*factor / (down==encoder?390.0:200.0));
    }
    void mouseUp(const MouseEvent&) override {
        if (down == encoder && !moved) press(encoder);
        if (down == throwKey) releaseThrow(false);
        down = none;
        repaint();
    }
    void mouseWheelMove(const MouseEvent& e, const MouseWheelDetails& wheel) override {
        const auto id = hit(e.position);
        if (id>output || wheel.deltaY==0) return;
        const auto direction = wheel.deltaY>0 ? 1 : -1;
        if (id==timeKnob && !controls.now.patch.sync) {
            auto& ms = controls.now.patch.milliseconds;
            ms = std::clamp(ms + direction*(e.mods.isShiftDown()?1:10),20,6000);
            show("TIME",readout(id)); send(); return;
        }
        const double step = id==encoder ? 1./260 : id==timeKnob ? 1./(fm::divisions.size()-1)
                           : e.mods.isShiftDown() ? .0025 : .02;
        setValue(id, value(id) + direction*step);
    }
    bool keyPressed(const KeyPress& key) override {
        if (key.getModifiers().isCommandDown() || key.getModifiers().isAltDown()) return false;
        const int c = key.getKeyCode();
        if (c==KeyPress::escapeKey) { stop(); arming=false; repaint(); return true; }
        if (c!='T' && c!=KeyPress::spaceKey && c!='K' && c!='E' && c!='B' && c!='M' && c!='R')
            return false;
        // A held physical key and an active momentary action are separate.
        // Kill or Return cancels Throw without rearming keyboard auto-repeat.
        if (held[c]) return true;
        held[c] = true;
        if (arming) return true;
        if (c=='T') {
            if (!keyHeld) { keyHeld = true; controls.now.throwing = true; send(); }
            return true;
        }
        if (c==KeyPress::spaceKey) { press(play); return true; }
        if (c=='K' || c=='E' || c=='B' || c=='M' || c=='R') {
            press(c=='K' ? kill : c=='E' ? echo : c=='B' ? bypass : c=='M' ? mark : recall);
            return true;
        }
        return false;
    }
    bool keyStateChanged(bool downEvent) override {
        if (!downEvent) pollReleases();
        return false;
    }
    void focusLost(FocusChangeType) override {
        down = none;
        cancelGesture();
        send();
    }

private:
    friend int offlineCheck(const File&);
    static constexpr const char* dialNames[] = {"CUTOFF","RESO","DRIVE","TIME","FEEDBACK","MIX","TEMPO","OUTPUT"};
    fm::Panel controls;
    std::unique_ptr<Clip> clip;
    Player player;
    std::unique_ptr<FileChooser> chooser;
    Control hover = none, down = none, flash = none;
    String liveName, status, notice, detail;
    double startValue = 0;
    PointF dragStart;
    int flashTicks = 0, infoTicks = 0, statusTicks = 0;
    bool moved = false, keyHeld = false, mouseHeld = false, arming = false, offline;
    float peak[2] = {};
    std::array<bool,128> held {};
    void releaseKey(int c) {
        held[c] = false;
        if (c == 'T' && keyHeld) releaseThrow(true);
    }
    void pollReleases() {
        for (int c=0; c<int(held.size()); ++c)
            if (held[c] && !KeyPress::isKeyCurrentlyDown(c)) releaseKey(c);
    }
    float scale() const { return std::min(float(getWidth())/width,float(getHeight())/height); }
    AffineTransform transform() const {
        auto z = scale();
        return AffineTransform::scale(z).translated((getWidth()-width*z)*.5f,(getHeight()-height*z)*.5f);
    }
    Control hit(PointF point) const {
        const auto pt = point.transformedBy(transform().inverted());
        if (arming) {
            if (area(output).contains(pt)) return output;
            if (area(startLive).contains(pt)) return startLive;
            return area(cancel).contains(pt) ? cancel : none;
        }
        for (int i=0; i<=input; ++i) if (area(Control(i)).contains(pt)) return Control(i);
        return none;
    }
    void timerCallback() override {
        if (player.active() && player.interrupted) { stop(); message("Audio interrupted. Press Play to restart"); }
        if (mouseHeld && !ModifierKeys::getCurrentModifiers().isAnyMouseButtonDown()) releaseThrow(false);
        pollReleases();
        if (flashTicks>0 && --flashTicks==0) { flash = none; repaint(); }
        if (infoTicks>0 && --infoTicks==0) { notice.clear(); repaint(); }
        if (statusTicks>0 && --statusTicks==0) { status.clear(); repaint(); }
        if (player.active()) {
            peak[0]=std::max(peak[0]*.89f,player.peakLeft.load());
            peak[1]=std::max(peak[1]*.89f,player.peakRight.load());
            repaint();
        }
    }
    String mode() const {
        constexpr const char* modes[] = {"OFF","LP","BP","HP"};
        return modes[int(controls.now.patch.filter)];
    }
    String readout(Control id) const {
        const auto& s = controls.now;
        const auto& p = s.patch;
        auto pct = [](float x){ return String(roundToInt(x*100))+"%"; };
        switch (id) {
            case cutoff: return p.cutoff>=1000 ? String(p.cutoff*.001f,2)+" kHz" : String(roundToInt(p.cutoff))+" Hz";
            case reso: return pct(p.resonance);
            case drive: return pct(p.drive);
            case timeKnob: return p.sync ? String(fm::divisions[p.division].text) : String(p.milliseconds)+" ms";
            case feedback: return pct(p.feedback);
            case mix: return pct(p.mix);
            case encoder: return String(s.bpm)+" BPM";
            case output: return pct(s.output);
            default: return {};
        }
    }
    static double normalised(Control id, const fm::Settings& s) {
        const auto& p = s.patch;
        switch (id) {
            case cutoff: return std::log(p.cutoff/35.) / std::log(18000./35.);
            case reso: return p.resonance;
            case drive: return p.drive;
            case timeKnob: return p.sync ? double(p.division)/(fm::divisions.size()-1) : std::log(p.milliseconds/20.) / std::log(300.);
            case feedback: return p.feedback/.96;
            case mix: return p.mix;
            case encoder: return (s.bpm-40)/260.;
            case output: return s.output;
            default: return 0;
        }
    }
    double value(Control id) const { return normalised(id,controls.now); }
    void setValue(Control id, double pos) {
        const double n = std::clamp(pos,0.,1.);
        auto& p = controls.now.patch;
        switch (id) {
            case cutoff: p.cutoff=float(35*std::pow(18000./35.,n)); break;
            case reso: p.resonance=float(n); break;
            case drive: p.drive=float(n); break;
            case timeKnob:
                if (p.sync) p.division=roundToInt(n*(fm::divisions.size()-1));
                else p.milliseconds=roundToInt(20*std::pow(300.,n));
                break;
            case feedback: p.feedback=float(.96*n); break;
            case mix: p.mix=float(n); break;
            case encoder: controls.turnEncoder(40+roundToInt(260*n)-controls.now.bpm); break;
            case output: controls.now.output=float(n); break;
            default: return;
        }
        show(dialNames[id],readout(id));
        send();
    }
    void send() { player.messages.publish(controls.now); repaint(); }
    void show(String name,String value) { notice = name; detail = value; infoTicks = 34; repaint(); }
    void message(String msg) { status = msg; statusTicks = 150; repaint(); }
    void releaseThrow(bool keyboard) {
        (keyboard?keyHeld:mouseHeld) = false;
        controls.now.throwing = keyHeld || mouseHeld;
        send();
    }
    void cancelGesture() { keyHeld = mouseHeld = controls.now.throwing = false; }
    void stop() {
        player.close();
        peak[0]=peak[1]=0;
        cancelGesture();
        send();
    }
    bool open(const File& file, bool demoMode) {
        stop();
        auto next = Clip::read(file,demoMode);
        if (!next) { message(demoMode ? "Keep FeedbackMatrix-demo.wav beside the app" : "Choose a mono or stereo WAV of up to two minutes"); return false; }
        clip = std::move(next);
        status.clear();
        repaint();
        return true;
    }
    void chooseWav() {
        stop();
        chooser = std::make_unique<FileChooser>("Choose a loop (up to two minutes)",File{},"*.wav");
        chooser->launchAsync(FileBrowserComponent::openMode|FileBrowserComponent::canSelectFiles,
            [safe=Component::SafePointer<PanelView>(this)](const FileChooser& fc) {
                const auto f = fc.getResult();
                if (safe && f.existsAsFile()) safe->open(f,false);
            });
    }
    void chooseInput() {
        stop();
        const auto names = player.enumerateInputs();
        if (names.isEmpty()) { message("No Windows input device found"); return; }
        PopupMenu menu;
        for (int i=0;i<names.size();++i) menu.addItem(i+1,names[i]);
        menu.showMenuAsync(PopupMenu::Options().withTargetComponent(this).withMinimumWidth(310),
            [safe=Component::SafePointer<PanelView>(this),names](int choice) {
                if (safe && choice>0) {
                    safe->stop();
                    safe->liveName = names[choice-1];
                    safe->arming = true;
                    safe->repaint();
                }
            });
    }
    void start(bool external) {
        stop();
        status.clear();
        if (offline) return;
        const auto error = player.start(external ? nullptr : clip.get(), external ? liveName : String(), controls.now);
        if (error.isNotEmpty()) message(error);
        repaint();
    }
    void press(Control id) {
        auto& s = controls.now;
        auto& p = s.patch;
        if (id==tap || id==mark || id==recall || id==kill) { flash=id; flashTicks=5; }
        switch (id) {
            case encoder: controls.pushEncoder(); show(p.sync?"SYNC":"FREE",readout(timeKnob)); break;
            case bypass: s.bypass=!s.bypass; break;
            case tap:
                if (controls.tap(Time::getMillisecondCounterHiRes())) show("TAP",readout(encoder));
                else show("TAP","AGAIN");
                break;
            case filter: p.filter=fm::Filter((int(p.filter)+1)%4); show("FILTER",mode()); break;
            case driveKey: p.driveOn=!p.driveOn; show("DRIVE",p.driveOn?readout(drive):String("OFF")); break;
            case mark: controls.mark(); show("MARK","STORED"); break;
            case recall:
                if (!controls.marked) { flash = none; flashTicks=0; }
                if (controls.recall()) { cancelGesture(); show("RETURN",readout(timeKnob)); }
                else show("RETURN","NO MARK");
                break;
            case echo: p.echo=!p.echo; break;
            case throwKey: mouseHeld=s.throwing=true; break;
            case kill: controls.kill(); cancelGesture(); show("KILL","CLEAR"); break;
            case play: if (player.active()) stop(); else start(false); break;
            case demo: open(Clip::demoPath(),true); break;
            case wav: if (!offline) chooseWav(); break;
            case input: if (!offline) chooseInput(); break;
            case startLive: if (arming) { arming=false; start(true); } break;
            case cancel: arming=false; break;
            default: break;
        }
        send();
    }

    void screen(Graphics& g) {
        const auto& s = controls.now;
        const auto& p = s.patch;
        const Box frame {610,24,201,110};
        g.setColour(rgb(0xff4b5053)); g.fillRoundedRectangle(frame.translated(0,1),8);
        g.setColour(rgb(0xff101314)); g.fillRoundedRectangle(frame,8);
        fill(g,frame.reduced(6),rgb(0xff13211f),rgb(0xff172c25),4);
        g.setColour(mint.withAlpha(.25f)); g.drawRoundedRectangle(frame.reduced(6),4,1);
        auto state = s.bypass ? "BYPASS" : s.throwing ? "THROW" : player.live() ? "LIVE" : player.active() ? "PLAY" : "STOP";
        text(g,state,{628,34,80,22},14,mint,Justification::centredLeft,true);
        text(g,readout(encoder),{709,34,84,22},14,mint,Justification::centredRight,true);
        g.setColour(mint.withAlpha(.62f)); g.drawHorizontalLine(57,628,793);
        const auto info = notice.isEmpty() ? readout(timeKnob) : detail;
        text(g,info,{628,59,165,40},info.length()>7 ? 27.f : 34.f,mint,Justification::centredLeft,true);
        auto line = (p.sync ? "SYNC " : "FREE ") + readout(feedback) + " FB  F:" + mode();
        text(g,notice.isEmpty()?line:notice,{628,98,165,22},14,mint,Justification::centredLeft,true);
    }
    void footer(Graphics& g) {
        g.setColour(rgb(0xff121518)); g.fillRect(0,640,width,98);
        g.setColour(rgb(0xff45494d)); g.drawHorizontalLine(640,0,width);
        if (arming) {
            text(g,"Use headphones. Check the input and lower Output before monitoring.",{40,649,810,33},18,coral,Justification::centredLeft);
            text(g,liveName,{40,684,810,29},16,paper,Justification::centredLeft,true);
            smallKey(g,area(startLive),"START LIVE",true,hover==startLive,coral);
            smallKey(g,area(cancel),"CANCEL",false,hover==cancel);
            return;
        }
        const bool running = player.active(), onInput = player.live();
        smallKey(g,area(play),running ? "STOP" : "PLAY",true,hover==play,running?mint:lilac);
        smallKey(g,area(demo),"DEMO",clip && clip->demo && !onInput,hover==demo);
        smallKey(g,area(wav),"WAV ...",clip && !clip->demo && !onInput,hover==wav);
        smallKey(g,area(input),"INPUT ...",onInput,hover==input,coral);
        if (status.isNotEmpty()) {
            text(g,status,{508,652,650,70},17,coral,Justification::centredLeft);
            return;
        }
        auto label = onInput ? "LIVE   /   "+liveName : clip ? clip->name : String("NO LOOP");
        text(g,label,{516,656,420,26},15,onInput?coral:paper,Justification::centredLeft,true);
        if (clip && !onInput) {
            float pos = player.progress.load();
            for (std::size_t i=0;i<clip->waveform.size();++i) {
                float h = 2+29*clip->waveform[i];
                float x = 517.f+3.26f*float(i);
                g.setColour(i < pos*128 ? lilac : rgb(0xff6e707e));
                g.fillRect(x,697-h*.5f,2.f,h);
            }
            g.setColour(paper); g.drawVerticalLine(517+int(pos*417),680,714);
            if (clip->demo) {
                g.setColour(lilac);
                g.fillPath([] { Path p; p.addTriangle(604,679,612,679,608,685); return p; }());
            }
        } else {
            text(g,onInput ? "STOP TO DISCONNECT" : "SELECT WAV ...",{516,682,420,28},14,grey,Justification::centredLeft,true);
        }
        for (int ch=0; ch<2; ++ch) {
            float y = 677.f + ch*22;
            text(g,ch?"R":"L",{962,y-11,19,22},14,grey,Justification::centred,true);
            for (int i=0; i<24; ++i) {
                const float amplitude = Decibels::decibelsToGain(-48.f+2*i);
                g.setColour(peak[ch] >= amplitude ? i>=22 ? coral : mint : slate);
                g.fillRect(988.f+7*i,y-4,5.f,8.f);
            }
        }
    }
};
} // namespace desktop
