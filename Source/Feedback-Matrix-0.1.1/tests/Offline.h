#pragma once
#include "VirtualDevice.h"

// Called only for --offline-check <empty output directory>. No window,
// physical device, microphone, system settings or background transport.
namespace desktop {
inline bool saveWave(const File& file, const AudioBuffer<float>& data, double rate) {
    std::unique_ptr<OutputStream> fileStream = file.createOutputStream();
    if (!fileStream) return false;
    WavAudioFormat format;
    auto config = AudioFormatWriterOptions().withNumChannels(data.getNumChannels())
        .withSampleRate(rate).withBitsPerSample(24);
    auto writer = format.createWriterFor(fileStream,config);
    return writer && writer->writeFromAudioSampleBuffer(data,0,data.getNumSamples());
}
inline int offlineCheck(const File& destination) {
    if (!destination.isDirectory() || destination.getNumberOfChildFiles(File::findFilesAndDirectories)>0) return 2;
    auto report = destination.getChildFile("report.txt").createOutputStream();
    if (!report || !report->openedOk()) return 2;
    auto& out = *report;
    int errors = 0;
    auto check = [&](bool ok, String label) {
        out << (ok ? "PASS " : "FAIL ") << label << "\n";
        if (!ok) ++errors;
        out.flush();
    };
    out << "LOADED " << File::getSpecialLocation(File::currentExecutableFile).getFullPathName()
        << "\nSOURCE " << Clip::demoPath().getFullPathName() << "\n";
    DeviceTrace trace;
    {
        auto window = startupWindow({});
        auto* panel = dynamic_cast<PanelView*>(window->getContentComponent());
        if (!panel) return 1;
        check(!window->isOnDesktop() && !panel->player.active() && !panel->player.kind
              && panel->liveName.isEmpty() && !panel->arming && panel->clip && panel->clip->demo,
              "empty argument path constructs normal window, no device or endpoint selected");
        panel->player.kind = std::make_unique<VirtualType>(trace);
        panel->press(play);
        check(trace.opened==1 && trace.callback && trace.selectedInput.isEmpty()
              && trace.out.toInteger()==3 && trace.in.isZero(),"Play opens only a virtual stereo output");
        panel->press(play);
        check(!trace.callback && trace.stopped==1 && trace.closed==1 && !panel->player.active(),
              "Stop detaches and closes output");
        panel->liveName = "Fake input";
        panel->press(startLive);
        check(!trace.callback && trace.opened==1,"cannot start an unarmed live input");
        panel->arming = true;
        const auto outputHit = panel->hit(PanelView::area(output).getCentre().transformedBy(panel->transform()));
        panel->setValue(outputHit,.125);
        check(outputHit==output && panel->controls.now.output==.125f && !trace.callback && trace.opened==1,
              "confirm view adjusts Output while disconnected");
        panel->press(startLive);
        if (trace.callback) {
            float a=.5f, b=-.25f, left=0, right=0;
            const float* inFrame[]{ &a,&b };
            float* outFrame[]{ &left,&right };
            trace.callback->audioDeviceIOCallbackWithContext(inFrame,2,outFrame,2,1,{});
            check(left==.0625f && right==-.03125f,"first live virtual frame uses lowered Output");
        }
        check(trace.callback && trace.opened==2 && trace.in.toInteger()==3
              && trace.selectedInput==panel->liveName && panel->player.live(),"confirmed virtual stereo input");
        panel->press(play);
        check(!trace.callback && trace.closed==2 && !panel->player.active() && !panel->arming,
              "Stop detaches and closes live input");
        panel->press(play);
        check(trace.opened==3 && trace.in.isZero() && trace.selectedInput.isEmpty(),
              "Play after live stop returns to output-only demo");
        panel->press(demo);
        check(trace.closed==3 && !trace.callback, "source change stops and closes");
        panel->arming = true; panel->press(startLive);
    }
    check(trace.opened==4 && trace.closed==4 && trace.stopped==4 && !trace.callback,
          "window destruction stops and closes live audio");
    PanelView view(true);
    auto& player = view.player;
    auto& s = view.controls.now;
    auto& p = s.patch;
    check(!player.active() && !view.arming && !player.live(), "cold launch with no device");
    check(view.clip && view.clip->demo && view.clip->rate==48000 && view.clip->data.getNumSamples()==153600,
          "bundled two-bar 48 kHz stereo demo decoded");
    if (!view.clip) return 1;
    auto snapshot = [&](const String& name) {
        auto image = view.createComponentSnapshot(view.getLocalBounds(),true,1.f);
        auto file = destination.getChildFile(name).createOutputStream();
        return image.isValid() && file && PNGImageFormat().writeImageToStream(image,*file);
    };
    check(snapshot("panel.png"),"full-size actual panel render");
    bool layout = true;
    for (auto size : {Point<int>{1200,738},Point<int>{800,492},Point<int>{1600,984}}) {
        view.setSize(size.x,size.y);
        for (int i=0;i<=input;++i)
            layout &= view.hit(PanelView::area(Control(i)).getCentre().transformedBy(view.transform()))==Control(i);
    }
    check(layout,"all controls hit at three scales");
    view.arming=true;
    bool confined=true;
    for (auto size : {Point<int>{800,492},Point<int>{1600,984},Point<int>{1200,738}}) {
        view.setSize(size.x,size.y);
        for (int i=0;i<=cancel;++i) {
            if (i==startLive || i==cancel) continue;
            const auto candidate=view.hit(PanelView::area(Control(i)).getCentre().transformedBy(view.transform()));
            confined &= candidate==(i==output?output:none);
        }
    }
    check(confined,"only Output pot remains usable at all confirmation scales");
    view.liveName="Virtual stereo input";
    check(snapshot("panel-confirm.png"),"confirmation render");
    check(view.hit(PanelView::area(play).getCentre())==none && view.hit(PanelView::area(startLive).getCentre())==startLive
          && !player.active(),"explicit separate confirmation for input");
    view.press(cancel);
    check(!view.arming && !player.active(), "cancel stays disconnected");
    view.press(encoder);
    view.setValue(timeKnob,1);
    check(!p.sync && p.milliseconds==6000,"free knob upper endpoint");
    view.setValue(timeKnob,0);
    check(p.milliseconds==20,"free knob lower endpoint");
    view.press(encoder);
    view.setValue(encoder,1);
    check(p.sync && p.division==0 && s.bpm==300,"encoder push and turn");
    view.setValue(encoder,0);
    check(s.bpm==40,"encoder lower endpoint");
    view.press(filter); view.press(driveKey); view.press(echo); view.press(throwKey);
    view.press(mark); view.setValue(output,.35); view.setValue(cutoff,.2); view.setValue(encoder,.5);
    view.press(bypass); view.press(kill); view.press(filter); view.press(recall);
    check(p.filter==fm::Filter::low && p.driveOn && p.echo && !s.throwing && p.cutoff==4200 && s.bypass
          && s.output==.35f && s.bpm==170,"panel Return excludes throw, clock, output and bypass");
    view.press(bypass); view.press(filter);
    view.flash = none;
    check(snapshot("panel-active.png"),"lit panel render");
    view.press(throwKey); view.focusLost(Component::focusChangedDirectly);
    check(!s.throwing,"focus loss releases Throw");
    view.press(throwKey); view.press(kill); view.releaseThrow(false);
    check(!s.throwing && !p.echo,"Kill overrides physically held Throw");

    for (auto action : {kill, recall, none}) {
        PanelView gestures(true);
        gestures.press(mark);
        KeyPress repeat('T');
        gestures.keyPressed(repeat);
        bool began = gestures.controls.now.throwing;
        if (action==none) gestures.focusLost(Component::focusChangedDirectly);
        else gestures.press(action);
        gestures.keyPressed(repeat);
        check(began && !gestures.controls.now.throwing, "held T auto-repeat suppressed after "
              + String(action==kill ? "Kill" : action==recall ? "Return" : "focus loss"));
    }
    for (auto action : {play, demo}) {
        PanelView gestures(true);
        gestures.keyPressed(KeyPress('T'));
        gestures.press(action);
        gestures.keyPressed(KeyPress('T'));
        check(!gestures.controls.now.throwing, "held T remains released on " + String(action==play ? "Stop" : "source change"));
    }
    {
        DeviceTrace keyTrace;
        PanelView gestures;
        gestures.player.kind = std::make_unique<VirtualType>(keyTrace);
        auto twice = [&](int key){ gestures.keyPressed(KeyPress(key)); gestures.keyPressed(KeyPress(key)); };
        twice(KeyPress::spaceKey);
        check(keyTrace.opened==1 && keyTrace.closed==0,"one Play edge per Space press");
        twice('E'); check(gestures.controls.now.patch.echo,"one Echo toggle per E press");
        twice('B'); check(gestures.controls.now.bypass,"one Bypass toggle per B press");
        twice('K'); check(gestures.controls.now.kills==1,"one Kill serial per K press");
        gestures.keyPressed(KeyPress('M'));
        gestures.setValue(cutoff,.4);
        gestures.keyPressed(KeyPress('M'));
        check(gestures.controls.saved.cutoff==4200,"one Mark per M press");
        gestures.keyPressed(KeyPress('R'));
        gestures.setValue(cutoff,.6);
        const auto edited=gestures.controls.now.patch.cutoff;
        gestures.keyPressed(KeyPress('R'));
        check(gestures.controls.now.patch.cutoff==edited,"one Return per R press");
        gestures.releaseKey(KeyPress::spaceKey);
        gestures.keyPressed(KeyPress(KeyPress::spaceKey));
        check(keyTrace.closed==1,"fresh Space after release stops playback");
        gestures.keyPressed(KeyPress('T'));
        gestures.press(kill);
        gestures.releaseKey('T');
        gestures.keyPressed(KeyPress('T'));
        check(gestures.controls.now.throwing,"fresh T after release reopens Throw");
        gestures.releaseKey('T');
        check(!gestures.controls.now.throwing,"T release closes Throw");
    }
    auto callback = [&](AudioBuffer<float>& dest,int offset,int length,const float* const* inputs=nullptr) {
        float* outputs[] {dest.getWritePointer(0,offset),dest.getWritePointer(1,offset)};
        player.audioDeviceIOCallbackWithContext(inputs,inputs?2:0,outputs,2,length,{});
    };
    constexpr int frames=153600;
    AudioBuffer<float> example(2,frames*2);
    view.controls={};
    const auto& original=view.clip->data;
    player.prepare(view.clip.get(),48000,s);
    // Throw just the step-08 attack. A second pass repeats the gesture at
    // higher feedback and cuts it while the return is still sounding.
    for (int base : {0,frames}) {
        auto render = [&](int start,int end) {
            for (int i=start; i<end; i+=137)
                callback(example,base+i,std::min(137,end-i));
        };
        render(0,33600);
        view.press(throwKey);
        render(33600,38200);
        view.releaseThrow(false);
        render(38200,40000);
        view.setValue(feedback,base==0 ? .8 : 1.);
        render(40000,92400);
        view.press(kill);
        render(92400,frames);
        int first=-1;
        double energy=0,tail=0;
        bool dry=true, exact=true, valid=true;
        for (int i=0;i<frames;++i) {
            for (int ch=0;ch<2;++ch) {
                const auto x=example.getSample(ch,base+i);
                const auto diff=x-.5f*original.getSample(ch,i);
                valid &= std::isfinite(x) && std::abs(x)<=1;
                if (diff!=0 && first<0) first=i;
                if (i>=48000 && i<52600) {
                    const auto ref=original.getSample(ch,i-14400);
                    exact &= std::abs(diff - ref*.30f) < .000001f;
                    energy += diff*diff;
                }
                if (i>=52600 && i<62400) exact &= diff==0;
                if (i>=91200 && i<92400) tail += diff*diff;
                if (i<48000 || i>=92640) dry &= diff==0;
            }
        }
        out << "Loop " << base/frames+1 << " first difference " << first << ", first return energy "
            << energy << ", pre-kill energy " << tail << "\n";
        check(first>=48000 && first<48008 && energy>.01 && exact, "Throw echoes the selected input only, 14400 samples later");
        check(dry && valid && tail>0,"dry kick and post-kill groove exactly match the dry reference");
    }
    check(saveWave(destination.getChildFile("Throw-and-Kill.wav"),example,48000),"6.4 s callback example written");

    AudioBuffer<float> colours(2,frames*2);
    view.controls={}; p.cutoff=1100; p.resonance=.5f;
    player.prepare(view.clip.get(),48000,s);
    for(int section=0;section<4;++section) {
        if(section) view.press(filter);
        callback(colours,section*frames/2,frames/2);
        double diff=0;
        for(int i=0;i<frames/2;++i) {
            const float delta=colours.getSample(0,section*frames/2+i)-.5f*original.getSample(0,(section%2)*frames/2+i);
            diff += delta*delta;
        }
        out << view.mode() << " residual energy " << diff << "\n";
        check(int(p.filter)==section && (section==0 ? diff==0 : diff>1), "audible control "+view.mode());
    }
    view.press(filter); check(p.filter==fm::Filter::off,"Filter cycles through Off");
    check(saveWave(destination.getChildFile("Filter-Off-LP-BP-HP.wav"),colours,48000),"filter comparison written");
    AudioBuffer<float> test(2,1000);
    player.prepare(view.clip.get(),44100,s);
    callback(test,0,1000);
    bool rateOK=true;
    for(int i=0;i<1000;++i) {
        double at=i*48000./44100;
        const float a=original.getSample(0,int(at)), b=original.getSample(0,int(at)+1);
        rateOK &= std::abs(test.getSample(0,i) - .5*(a+(at-int(at))*(b-a)))<1.e-6;
    }
    check(rateOK,"loop resampled at 44.1 kHz");
    view.press(echo); view.press(filter); view.press(driveKey); view.press(bypass);
    player.prepare(nullptr,48000,s);
    const float* stereo[] {original.getReadPointer(0),original.getReadPointer(1)};
    callback(test,0,1000,stereo);
    bool originalStereo=true;
    for(int i=0;i<1000;++i) for(int ch=0;ch<2;++ch)
        originalStereo &= test.getSample(ch,i)==.5f*original.getSample(ch,i);
    check(originalStereo,"synthetic stereo callback bypass at Output gain");
    callback(test,0,1000);
    check(test.getMagnitude(0,1000)==0,"missing live input is silent");
    player.audioDeviceStopped();
    callback(test,0,1000,stereo);
    check(test.getMagnitude(0,1000)==0,"interruption cannot auto-resume");
    view.stop();
    callback(test,0,1000,stereo);
    check(test.getMagnitude(0,1000)==0,"stopped callback silent");
    AudioBuffer<float> mono(1,12);
    for(int i=0;i<12;++i) mono.setSample(0,i,.125f*i-.75f);
    const auto fixture=destination.getChildFile("mono.wav");
    check(saveWave(fixture,mono,32000) && view.open(fixture,false)
          && !view.clip->demo && view.clip->rate==32000 && view.clip->data.getSample(1,3)==-.375f,
          "user WAV route reads mono and duplicates both channels");
    check(!view.open(destination.getChildFile("panel.png"),false) && view.clip->rate==32000 && !player.active(),
          "invalid WAV leaves prior selection stopped");
    check(view.open(Clip::demoPath(),true) && !player.active(),"Demo reselect remains stopped");
    out << "ERRORS " << errors << "\n";
    return errors ? 1 : 0;
}
} // namespace desktop
