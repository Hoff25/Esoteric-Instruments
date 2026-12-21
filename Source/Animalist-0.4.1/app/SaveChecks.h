// SPDX-License-Identifier: AGPL-3.0-only
// Regression probes for the actual panel and save path. Fixtures are always test-owned.
void Diagnostics::saveChecks(const File& dir,Evidence& t){
    const auto testDir=dir.getNonexistentChildFile("Save conflicts","");
    if(testDir.createDirectory().failed())throw std::runtime_error("create save test folder");
    const auto first=after16(),newer=response();
    const auto replacement=encode(newer);
    auto validOriginal=[&](const char* name){
        auto path=testDir.getChildFile(name);
        if(!writeSession(path,first))throw std::runtime_error("create document");
        return path;
    };
    auto unchanged=[&](File f){
        MemoryBlock b;
        return f.loadFileAsData(b)&&b==replacement;
    };
    {
        const auto f=validOriginal("Same stamp.emxstudy");
        Runtime r;Panel ui(r,false);
        if(!ui.openFrom(f))throw std::runtime_error("open same-stamp fixture");
        ui.submit({Op::Mute,Kick,0,1});
        const auto stamp=f.getLastModificationTime();
        const auto length=f.getSize();
        const bool ok=f.replaceWithData(replacement.getData(),replacement.getSize())&&f.setLastModificationTime(stamp)
                    &&stamp==f.getLastModificationTime()&&f.getSize()==length&&unchanged(f);
        t.check(ok,"conflict fixture is a different valid session of the same size and timestamp");
        t.check(!ui.quickSaveReady(),"same-size same-time replacement blocks Quick Save");
        auto state=r.link.view().state;
        t.check(!ui.saveTo(f,state.session,state.revision)&&ui.dirty()&&unchanged(f),
                "quick-save commit guard preserves external session and keeps current edits");
        const auto alt=testDir.getChildFile("My copy.emxstudy");
        t.check(ui.saveTo(alt,state.session,state.revision)&&ui.quickSaveReady()&&unchanged(f),
                "Save as after a conflict leaves the other document intact");
    }
    {
        const auto f=validOriginal("Opening.emxstudy");
        Runtime r;Panel ui(r,false);
        auto type=std::make_unique<SimType>();auto* device=type.get();r.type=std::move(type);
        if(!r.connect("One",48000,512))throw std::runtime_error("connect for open test");
        bool changed=false;
        device->onCreate=[&]{if(!changed)changed=f.replaceWithData(replacement.getData(),replacement.getSize());};
        const bool installed=ui.openFrom(f);
        r.disconnect();
        t.check(installed&&changed&&unchanged(f)&&encode(r.link.view().state.session)==encode(first),
                "session replaced on disk during simulated audio reconnection");
        t.check(!ui.quickSaveReady(),"opening captures the bytes actually parsed before reconnect");
    }
    {
        const auto f=validOriginal("Publishing.emxstudy");
        const bool wrote=writeSession(f,Session{},Bank{},false,[](const File& target){
            const auto data=encode(response());
            if(!target.replaceWithData(data.getData(),data.getSize()))throw std::runtime_error("late replacement failed");
        });
        t.check(!wrote&&unchanged(f),"external edit immediately before publication survives");
        const auto absent=testDir.getChildFile("Late arrival.emxstudy");
        const bool created=writeSession(absent,Session{},Bank{},false,[](const File& target){
            const auto data=encode(response());
            if(!target.replaceWithData(data.getData(),data.getSize()))throw std::runtime_error("late creation failed");
        });
        t.check(!created&&unchanged(absent),"new document appearing during Save As survives");
    }
    {
        const auto f=validOriginal("Repeated saves.emxstudy");
        Runtime r;Panel ui(r,false);
        bool ok=ui.openFrom(f);
        for(int i=1;i<=3;++i){
            ui.submit({Op::Level,Kick,0,90+i});
            ok=ok&&ui.quickSaveReady()&&ui.dirty();
            if(ok)ui.keyPressed(KeyPress('S',ModifierKeys(ModifierKeys::ctrlModifier),0));
            Session read;
            ok=ok&&!ui.dirty()&&readSession(f,read)&&read.patterns[0].level[Kick]==90+i;
        }
        t.check(ok,"three unchanged Ctrl S destinations update to each exact new version");
    }
}
int runSaveChecks(const File& dir){
    if(dir.createDirectory().failed())return 2;
    Evidence t;
    try{Diagnostics::saveChecks(dir,t);}catch(const std::exception& e){t.check(false,e.what());}
    t.lines<<"Passed "<<t.passed<<"  Failed "<<t.failed<<"\n";
    if(!dir.getChildFile("checks.txt").replaceWithText(t.lines))return 2;
    return t.failed==0?0:1;
}
