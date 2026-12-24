// Exercise the actual bundle's diagnostic path without issuing any Bitwig commands.
static void testReport(VST3PluginFormat& format,const PluginDescription& desc,const File& path){
    auto folder=path.getParentDirectory();
    if(folder.getParentDirectory().getFileName()!="playtests"){check(false,"private test location");return;}
    String deadline=String(Time::currentTimeMillis()+90000);
    auto marker=folder.getChildFile("Probe.arm");
    auto reports=[&]{return folder.findChildFiles(File::findFiles,false,"Probe-"+deadline+"-*.json");};
    String reason;
    auto create=[&](){return format.createInstanceFromDescription(desc,48000,192,reason);};
    auto control=create();
    if(!control||!marker.replaceWithText(deadline)){check(false,"diagnostic fixture");return;}
    auto armed=create();
    marker.replaceWithText("0");
    auto expired=create();
    marker.replaceWithText(deadline);
    if(!armed||!expired){check(false,"three test instances");return;}
    for(auto* fx:{control.get(),armed.get(),expired.get()}){
        auto layout=fx->getBusesLayout();layout.inputBuses.set(1,AudioChannelSet::stereo());
        fx->setBusesLayout(layout);fx->setRateAndBufferSizeDetails(48000,192);fx->prepareToPlay(48000,192);
        auto set=[&](String label,float value){
            for(auto* q:fx->getParameters())if(q->getName(64)==label)q->setValueNotifyingHost(value);
        };
        set("Monitor",0);set("Dual mono",0);set("Algorithm",0);set("Align A",0);
        set("Output",90.f/102);set("Morph level",90.f/102);set("Mix",0);
        MidiBuffer m;AudioBuffer<float> data(4,192);
        for(int i=0;i<60;i++){
            if(i==40)set("Dual mono",1);
            set("Crossfade",i/60.f);set("Morph",1-i/60.f);set("Complexity",i/60.f);
            for(int ch=0;ch<4;ch++)FloatVectorOperations::fill(data.getWritePointer(ch),ch>=2&&i<20?0.f:.1f,192);
            fx->processBlock(data,m);
        }
        MemoryBlock saved;fx->getStateInformation(saved);
    }
    Timer::callAfterDelay(1450,[]{MessageManager::getInstance()->stopDispatchLoop();});
    MessageManager::getInstance()->runDispatchLoop();
    auto found=reports();
    marker.replaceWithText("0");
    check(found.size()==1,"only the explicitly armed instance wrote a report");
    if(found.size()==1){
        auto value=JSON::parse(found[0]);
        std::printf("%s\n",JSON::toString(value,true).toRawUTF8());
        auto count=[&](const char* key){return int(value.getProperty(key,-1));};
        check(value.getProperty("host","").toString()=="Probe"&&count("blocks")==60&&count("lastBlockSize")==192,"real VST3 counters identify test host");
        check(count("externalBus")==40&&count("externalSignal")==20&&count("bothSignals")==20&&count("dualMono")==20,"quiet B and dual mono excluded from external input signal count");
        check(count("xChanges")>50&&count("yChanges")>50&&count("complexityChanges")>50&&count("outputSignal")>0,"controller and signal observations");
    }
    for(auto* fx:{control.get(),armed.get(),expired.get()})fx->releaseResources();
}
