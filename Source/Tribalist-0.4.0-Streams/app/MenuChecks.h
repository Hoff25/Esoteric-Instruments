// SPDX-License-Identifier: AGPL-3.0-only
// Included once inside namespace studio. No preference file outside this test folder.
void Diagnostics::menuChecks(const File& dir,Evidence& t,float scale){
    PadProbe pad;
    auto& ui=pad.ui;
    auto& runtime=pad.runtime;
    auto& link=runtime.link;
    link.quiesced();
    ui.install(after16(),"After 16");
    ui.preferenceFile=dir.getChildFile(scale==1?"Menu-settings.xml":"Menu-settings-150.xml");
    t.check(ui.theme==Panel::canopyId && ui.layoutHeight()==842,"Canopy is the factory finish");
    ui.messageUntil=0;
    link.begin(48000);
    pad.draw(scale);
    auto click=[&](int a,int b){pad.click(float(a),float(b));};
    auto keyboard=[&](int key,int mods=0){
        ui.keyPressed(KeyPress(key,ModifierKeys(mods),0));pad.run();pad.draw(scale);
    };
    auto image=[&](String label){
        if(scale==1)pad.snap(dir.getChildFile("Menu-"+label+".png"),scale);
    };
    const auto before=encode(pad.state().session);
    click(68,95);
    click(1064,34);
    t.check(ui.menuPage==Panel::SessionPage && pad.state().playing,"drawer opens during playback");
    image("Session");
    click(479,326);
    t.check(ui.menuPage==Panel::ThemePage,"themes tab");
    image("Themes");
    for(int i=1;i<=6;++i){
        click(823+151*((i-1)%2),216+120*((i-1)/2));
        t.check(ui.theme==i,"finish "+String(i)+" selected");
        keyboard(KeyPress::F10Key);
        image("Finish-"+String(i));
        keyboard(KeyPress::F10Key);
        click(479,326);
    }
    t.check(!ui.dirty() && before==encode(pad.state().session) && pad.state().playing,"themes leave playback and session untouched");
    {Runtime other;Panel alt(other,false);
     alt.preferenceFile=ui.preferenceFile;alt.restorePreferences();
     t.check(alt.theme==6,"per-device theme restored by a fresh panel");}
    click(967,588);
    t.check(ui.theme==Panel::canopyId && pad.state().playing && !ui.dirty() &&
        before==encode(pad.state().session),"Canopy returns during playback without editing music");
    {Runtime other;Panel alt(other,false);
     alt.theme=3;alt.preferenceFile=ui.preferenceFile;alt.restorePreferences();
     t.check(alt.theme==Panel::canopyId,"Canopy selection persists after restarting");}
    click(795,588);click(478,213);
    t.check(ui.theme==0 && ui.menuPage==Panel::ExportPage,"restore original and open Export");
    click(852,204);click(933,294);click(962,350);
    t.check(ui.exportMode==1&&ui.exportBars==8&&ui.exportTail,"stems options accept eight bars and tail");
    image("Stems");
    click(1000,201);image("Sample-set");
    t.check(ui.exportMode==2,"sample set path from drawer");
    click(694,201);click(768,356);click(660,294);
    t.check(ui.exportMode==0 && ui.exportBars==1 && !ui.exportTail,"mix options switch back to one exact bar");
    click(468,268);image("Audio");
    t.check(ui.menuPage==Panel::AudioPage,"audio tab opens without a hardware scan");
    click(690,215);
    t.check(pad.state().playing&&ui.info.contains("Stop playback"),"live audio changes refused");
    ui.messageUntil=0;
    click(490,385);image("Tutorials");
    t.check(ui.menuPage==Panel::HelpPage,"tutorials tab");
    click(710,195);
    for(int i=0;i<6;++i){
        t.check(ui.menuPage==Panel::GuidePage && ui.lessonId==i,"tutorial "+String(i+1));
        if(i==4)image("Fill-lesson");
        click(953,608);
    }
    t.check(ui.menuPage==Panel::ClosedPage && pad.state().playing&&before==encode(pad.state().session),"tutorial close leaves the groove playing");
    keyboard(KeyPress::F1Key);click(722,604);image("Keys");
    t.check(ui.menuPage==Panel::KeysPage,"F1 and keyboard reference");
    keyboard(KeyPress::backspaceKey);keyboard(KeyPress::tabKey);keyboard(KeyPress::returnKey);
    t.check(ui.menuPage==Panel::SessionPage,"keyboard opens Session");
    click(312,189);
    t.check(ui.menuPage==Panel::ClosedPage && !pad.state().session.mute[0],"click outside only dismisses, never mutes");
    keyboard('E',ModifierKeys::ctrlModifier);
    t.check(ui.menuPage==Panel::ExportPage,"Ctrl E");
    keyboard(KeyPress::escapeKey);
    t.check(ui.menuPage==Panel::ClosedPage&&!pad.state().playing,"Escape stops from drawer");
    keyboard('N',ModifierKeys::ctrlModifier);
    t.check(ui.menuPage==Panel::StartPage,"Ctrl N prompts for project type");
    image("New");click(784,290);image("Presets");
    t.check(ui.menuPage==Panel::PresetPage,"preset picker opens with no changes");
    // Install works with no device. Avoid driving this offline engine as an audio callback.
    link.quiesced();
    auto offline=[&](int x,int y){
        auto ev=pad.event(float(x),float(y),float(y));ui.mouseDown(ev);ui.mouseUp(ev);pad.draw(scale);
    };
    offline(748,280);
    t.check(ui.menuPage==Panel::ClosedPage&&encode(pad.state().session)==encode(response())&&!ui.dirty(),"load Response as a fresh document");
    offline(1066,37);offline(741,197);offline(741,220);
    t.check(ui.title=="Untitled"&&encode(pad.state().session)==encode(Session{})&&!ui.quickSaveReady(),"new empty document has no inherited save path");
    ui.install(after16(),"After 16");
    const auto f=dir.getChildFile(scale==1?"New-V3.emxstudy":"New-V3-150.emxstudy");
    t.check(ui.saveTo(f,pad.state().session,pad.state().revision)&&ui.quickSaveReady()&&ui.recents.size()==1,"current file remembered after Save as");
    ui.submit({Op::Mute,Kick,0,1});
    ui.save();
    Session copy;
    t.check(readSession(f,copy)&&copy.mute[Kick]&&!ui.dirty(),"Save updates current session and clears dirty");
    ui.install(examples(),"Night Relay");offline(1064,34);offline(734,511);
    t.check(ui.title==f.getFileNameWithoutExtension()&&pad.state().session.mute[Kick]&&ui.quickSaveReady(),"open recent document");
    t.check(f.appendText("changed")&&!ui.quickSaveReady(),"changed file will prompt for a new name");
    ui.install(after16(),"After 16");offline(1066,34);offline(1001,476);
    t.check(ui.recents.isEmpty()&&f.existsAsFile(),"clear list leaves files intact");
    ui.showMenu(Panel::ClosedPage);
    const auto old=File::getCurrentWorkingDirectory().getChildFile("reference/V2/Response.emxstudy");
    t.check(ui.openFrom(old)&&!ui.quickSaveReady(),"legacy open always routes Save to a new name");
    if(scale==1){
        ui.install(after16(),"After 16");
        const auto example=dir.getChildFile("After-16-Menu-Kit");
        ui.beginExport(example,2,1,false,pad.state().session,runtime.assets);
        if(ui.renderJob.valid())ui.renderJob.wait();
        ui.checkExport();
        t.check(ui.lastExport==example && example.getNumberOfChildFiles(File::findFiles,"*.wav")==8,
                "UI export worker renders both starter kits and publishes all eight hits. "+ui.info);
        ui.beginExport(example,2,1,false,pad.state().session,runtime.assets);
        if(ui.renderJob.valid())ui.renderJob.wait();
        ui.checkExport();
        t.check(ui.info.containsIgnoreCase("taken")&&example.getNumberOfChildFiles(File::findFiles,"*.wav")==8,
                "worker reports collision, existing kit unchanged");
        // Compare an edited live engine with the same gestures in isolation while a worker
        // renders an immutable copy. Its file must match the earlier, unedited state.
        const auto copy=pad.state().session;
        const auto bounce=dir.getChildFile("Playing.wav");
        link.begin(48000);
        Engine control;
        bool same=control.prepare(48000)&&control.load(copy)&&control.apply({Op::Play})&&link.submit({Op::Play});
        float a[257]{},b[257]{};
        pad.run(257);control.process(a,b,257);
        ui.beginExport(bounce,0,2,false,copy,runtime.assets);
        bool ranDuringJob=false;
        for(int i=0;i<200;++i){
            if(i==2||i==113){
                Command change{Op::Mute,Kick,0,i==2?1:0};
                same=link.submit(change)&&control.apply(change)&&same;
            }
            if(ui.renderJob.valid()&&ui.renderJob.wait_for(std::chrono::seconds(0))!=std::future_status::ready)
                ranDuringJob=true;
            const int n=i%3==0?127:257;
            pad.run(n);control.process(a,b,n);
            same=same&&std::equal(a,a+n,pad.a)&&std::equal(b,b+n,pad.b);
        }
        if(ui.renderJob.valid())ui.renderJob.wait();
        ui.checkExport();
        t.check(same&&ranDuringJob&&pad.state().playing,"simulated playback and edits stay sample-identical during export");
        link.quiesced();
        const auto clean=dir.getChildFile("Clean.wav");
        t.check(writeExport(clean,ExportKind::Mix,2,false,copy,runtime.assets).isEmpty()
            &&ui.lastExport==bounce&&clean.hasIdenticalContentTo(bounce),"snapshot export excludes later live edits");
    }
}
