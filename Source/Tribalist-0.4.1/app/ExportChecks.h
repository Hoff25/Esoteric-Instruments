// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
// Included once by Exports.cpp within studio, also exercises the publication race.
void runExportChecks(const juce::File& folder,
                     const std::function<void(bool,const juce::String&)>& check){
    using namespace emx;
    using juce::ByteOrder;
    using juce::MemoryBlock;
    const auto dir=folder.getNonexistentChildFile("Export checks",{});
    if(dir.createDirectory().failed()){check(false,"create export checks directory");return;}
    auto file=[&](const String& name){return dir.getChildFile(name);};
    auto asset=std::make_shared<Asset>();
    asset->name="Edited hit.wav";
    asset->rate=8000;
    asset->pcm.resize(800,0.5f);
    asset->pcm.front()=-0.75f;
    asset->pcm.back()=1.f;
    Bank bank{};
    bank[0]=bank[1]=asset;
    Session s;
    s.slot=1;s.tempo=1379;
    auto& p=s.patterns[1];
    p.kickBody=96;
    p.steps[Kick][0]=p.pin[Kick][0]=p.steps[Kick][15]=1;
    p.sound[Kick].delay=109;
    p.sound[Snare]={userBase,-12,200,800,0,60,2,70,0,0};
    s.patterns[0].sound[Open].source=userBase;
    s.patterns[0].sound[Kick]={1,12,100,900,1,55,1,90,0,0};
    for(int id=1;id<Accent;++id){
        s.mute[id]=1;
        p.steps[id][id]=1;
    }
    const auto before=encode(s);
    const auto mix=file("Mix.wav"),stems=file("Stems"),set=file("Kit");
    const auto error=writeExport(mix,ExportKind::Mix,1,false,s,bank);
    const int frames=int(std::ceil(48000.*2400/s.tempo));
    MemoryBlock wave;
    bool ok=error.isEmpty() && mix.loadFileAsData(wave) && wave.getSize()==size_t(44+frames*6);
    auto* data=static_cast<const std::uint8_t*>(wave.getData());
    check(ok && !std::memcmp(data,"RIFF",4) && !std::memcmp(data+8,"WAVEfmt ",8) &&
          ByteOrder::littleEndianInt(data+4)==wave.getSize()-8 && ByteOrder::littleEndianInt(data+40)==frames*6 &&
          ByteOrder::littleEndianShort(data+20)==1 && ByteOrder::littleEndianShort(data+22)==2 &&
          ByteOrder::littleEndianInt(data+24)==48000 && ByteOrder::littleEndianShort(data+34)==24,
          "export stereo PCM24 at 48 kHz, exact fractional-tempo bar "+error);

    Engine reference;
    std::vector<float> left(frames),right(frames);
    ok=ok && reference.load(s) && reference.apply({Op::Play});
    reference.process(left.data(),right.data(),frames);
    bool stereo=false;
    for(int i=0;ok && i<frames;++i){
        stereo|=left[i]!=right[i];
        for(int ch=0;ch<2;++ch){
            const auto* q=data+44+6*i+3*ch;
            const int sample=q[0]+256*q[1]+65536*q[2]-(q[2]>=128?16777216:0);
            ok&=sample==std::lround((ch?right[i]:left[i])*8388607.);
        }
    }
    check(ok && stereo,"mix matches engine sample for sample, slot B, mutes and stereo delay");

    const auto stemError=writeExport(stems,ExportKind::Stems,1,false,s,bank);
    ok=stemError.isEmpty() && stems.getNumberOfChildFiles(File::findFiles,"*.wav")==6 &&
       stems.getChildFile("01 Kick.wav").hasIdenticalContentTo(mix);
    String why;
    for(int id=1;id<Accent;++id){
        const auto track=loadWave(stems.getChildFile(String(names[id])+".wav"),why);
        const int start=int(std::ceil(id*48000.*150/s.tempo));
        ok=ok && track && track->pcm.size()==size_t(frames) &&
           std::all_of(track->pcm.begin(),track->pcm.begin()+start,[](float x){return x==0;}) &&
           std::any_of(track->pcm.begin()+start,track->pcm.begin()+start+96,[](float x){return std::abs(x)>1.e-6f;});
    }
    check(ok,"six aligned solo stems include muted parts, imported hit and both synths "+stemError);

    auto dry=s;
    dry.patterns[1].sound[Kick].delay=0;
    const auto tailFile=file("Decay.wav");
    const auto tailError=writeExport(tailFile,ExportKind::Mix,2,true,dry,bank);
    const auto decayWave=loadWave(tailFile,why);
    const int boundary=int(std::ceil(2*48000.*2400/s.tempo));
    check(tailError.isEmpty() && decayWave && decayWave->pcm.size()==size_t(boundary+96000) &&
          std::any_of(decayWave->pcm.begin()+boundary,decayWave->pcm.begin()+boundary+1000,
                      [](float x){return std::abs(x)>.0001f;}) &&
          std::all_of(decayWave->pcm.end()-8000,decayWave->pcm.end(),[](float x){return x==0;}),
          "two-bar export with 2 s decay, active drum rings out and pinned downbeat does not repeat");

    const auto kitError=writeExport(set,ExportKind::Kit,1,false,s,bank);
    const auto map=set.getChildFile("Sample set.txt").loadFileAsString();
    ok=kitError.isEmpty() && set.getNumberOfChildFiles(File::findFiles,"*.wav")==9;
    for(auto prefix:{"A ","B "})for(int id:drums){
        const auto name=String(prefix)+names[id]+".wav";
        const auto hit=loadWave(set.getChildFile(name),why);
        ok=ok && map.contains(name) && hit && hit->rate==48000 &&
            std::any_of(hit->pcm.begin(),hit->pcm.end(),[](float x){return std::abs(x)>.0001f;});
    }
    const auto edited=loadWave(set.getChildFile("B 02 Snare.wav"),why);
    check(ok && edited && edited->pcm.front()>0 && edited->pcm.size()>5760 &&
          map.contains("Clean Kick") && map.contains("Edited hit.wav") && map.contains("pitch -12"),
          "eight mapped A/B hits with model, edited factory and trimmed pitched import "+kitError);
    const auto raw=loadWave(set.getChildFile("Source-13.wav"),why);
    check(raw && raw->rate==asset->rate && raw->pcm==asset->pcm && encode(s)==before,
          "one exact native-rate float source per assigned ID, unused bank omitted, session unchanged");

    MemoryBlock kept;
    check(writeExport(mix,ExportKind::Mix,2,true,s,bank).isNotEmpty() &&
          writeExport(set,ExportKind::Stems,1,false,s,bank).isNotEmpty() &&
          mix.loadFileAsData(kept) && kept==wave && set.getChildFile("Sample set.txt").loadFileAsString()==map,
          "export refuses existing file and directory without changing contents");
    bool refused=false;
    File temp;
    try{
        Staging pending(mix,false);
        temp=pending.path;
        pending.text({},"candidate");
        try{pending.publish(mix);}catch(const String&){refused=true;}
    }catch(const String&){}
    MemoryBlock current;
    check(refused && !temp.exists() && mix.loadFileAsData(current) && current==wave,
          "late publication collision preserves destination and cleans staging file");

    const auto bad=file("Bad.wav");
    auto invalid=s;
    invalid.tempo=0;
    check(writeExport(bad,ExportKind::Mix,1,false,invalid,bank).isNotEmpty() &&
          writeExport(bad,ExportKind::Mix,3,false,s,bank).isNotEmpty() &&
          writeExport(bad,ExportKind::Mix,1,false,s,{}).isNotEmpty() && !bad.exists(),
          "invalid session, duration or missing binding leaves no output");
    auto damaged=std::make_shared<Asset>(*asset);
    damaged->pcm[300]=std::numeric_limits<float>::quiet_NaN();
    bank[0]=damaged;
    const auto failed=file("Bad set");
    check(writeExport(failed,ExportKind::Kit,1,false,s,bank).isNotEmpty() && !failed.exists(),
          "nonfinite source rejected before sample-set publication");
    bank[0]=asset;
    auto silent=s;
    silent.patterns[1].sound[Snare].gain=0;
    check(writeExport(failed,ExportKind::Kit,1,false,silent,bank).isNotEmpty() && !failed.exists() &&
          dir.getNumberOfChildFiles(File::findFilesAndDirectories,".vt-*.tmp")==0,
          "late silent hit aborts entire kit and cleans partial files");

    // A plays the imported waveform at the downbeat. B starts on the last
    // sixteenth and should ring into the tail without a second A trigger.
    Session calls;
    auto& d=calls.patterns[0].devices;
    d.hits[0]=1;
    d.hits[1]=0x8000;
    d.voice[0][VSource]=userBase;
    d.voice[0][VLength]=0;
    d.voice[1][VLength]=61;
    for(auto& voice:d.voice)voice[VEcho]=voice[VSpace]=0;
    auto phrase=std::make_shared<Asset>();
    phrase->rate=8000;
    phrase->name="Private test clip.wav";
    for(int i=0;i<800;++i)phrase->pcm.push_back(float(.4*std::sin(.19*i)));
    Bank voiceBank{};
    voiceBank[0]=phrase;
    const auto voiceMix=file("Calls.wav"),voiceStems=file("Calls"),voiceKit=file("Drum kit");
    const auto initial=encode(calls);
    check(writeExport(voiceMix,ExportKind::Mix,1,true,calls,{}).isNotEmpty() && !voiceMix.exists(),
          "missing voice-only sample blocks publication");
    const auto mixResult=writeExport(voiceMix,ExportKind::Mix,1,true,calls,voiceBank);
    const auto stemResult=writeExport(voiceStems,ExportKind::Stems,1,true,calls,voiceBank);
    const int bar=48000*2400/calls.tempo,total=bar+2*48000;
    const auto mixClip=loadWave(voiceMix,why);
    const auto a=loadWave(voiceStems.getChildFile("Voice A.wav"),why);
    const auto b=loadWave(voiceStems.getChildFile("Voice B.wav"),why);
    auto audible=[](const Asset& clip,int first,int end){
        return std::any_of(clip.pcm.begin()+first,clip.pcm.begin()+end,
                           [](float x){return std::abs(x)>.00001f;});
    };
    bool isolated=stemResult.isEmpty() && voiceStems.getNumberOfChildFiles(File::findFiles,"*.wav")==8 &&
                  a && b && a->pcm.size()==size_t(total) && b->pcm.size()==size_t(total) &&
                  audible(*a,0,bar/4) && !audible(*a,bar/2,total) &&
                  !audible(*b,0,15*bar/16) && audible(*b,15*bar/16,bar) &&
                  audible(*b,bar,bar+4800) && !audible(*b,total-4800,total);
    for(int id=0;id<Accent && isolated;++id){
        const auto track=loadWave(voiceStems.getChildFile(String(names[id])+".wav"),why);
        isolated=track && track->pcm.size()==size_t(total) && !audible(*track,0,total);
    }
    check(isolated,"two isolated granular stems, silent classic tracks, no tail retrigger "+stemResult);
    check(mixResult.isEmpty() && mixClip && mixClip->pcm.size()==size_t(total) &&
          audible(*mixClip,0,bar/4) && audible(*mixClip,bar,bar+4800) &&
          !audible(*mixClip,total-4800,total) && encode(calls)==initial,
          "voice-only mix includes both calls, keeps decay and preserves session "+mixResult);

    auto layers=calls;
    auto& ld=layers.patterns[0].devices;
    ld.hits[2]=4;ld.hits[3]=8;ld.cycle[3]=11;
    layers.streamMute[3]=layers.streamMute[streamCount]=1;
    const auto mutePath=file("Leads muted.wav"),all=file("Four stems");
    const auto silentErr=writeExport(mutePath,ExportKind::Mix,1,false,layers,voiceBank);
    const auto layersErr=writeExport(all,ExportKind::Stems,1,false,layers,voiceBank);
    const auto nothing=loadWave(mutePath,why),three=loadWave(all.getChildFile("Voice C.wav"),why);
    const auto four=loadWave(all.getChildFile("Voice D.wav"),why);
    check(silentErr.isEmpty() && layersErr.isEmpty() && nothing && three && four &&
          nothing->pcm.size()==size_t(bar) && three->pcm.size()==size_t(bar) && four->pcm.size()==size_t(bar) &&
          all.getNumberOfChildFiles(File::findFiles,"*.wav")==10 && !audible(*nothing,0,bar) &&
          audible(*three,bar/8,bar/4) && audible(*four,3*bar/16,bar/4) && !audible(*four,0,3*bar/16),
          "group-muted mix and isolated stems for all four independent streams");
    calls.tempo=200;
    d.kick[KOn]=1;
    d.kick[KDecay]=127;
    const auto kitResult=writeExport(voiceKit,ExportKind::Kit,1,false,calls,voiceBank);
    const auto rain=loadWave(voiceKit.getChildFile("A 01 Kick.wav"),why);
    check(kitResult.isEmpty() && voiceKit.getNumberOfChildFiles(File::findFiles,"*.wav")==8 &&
          !voiceKit.getChildFile("Source-13.wav").exists() &&
          voiceKit.getChildFile("Sample set.txt").loadFileAsString().contains("Rainforest Kick") &&
          rain && rain->pcm.size()>120000 && audible(*rain,110000,120000),
          "drum kit keeps the long 20 BPM Rainforest tail and omits the private voice WAV "+kitResult);
}
