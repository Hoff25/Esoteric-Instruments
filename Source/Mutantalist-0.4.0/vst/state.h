#pragma once
// Windows x64 little-endian records. No addresses, file paths, handles or
// transient transport flags are saved. Validate the entire stream before
// replacing either working copy.
struct Preset {
    int32 fields[47]{};
    bool transfer(Patch& p,bool loading){
        int n=0;
        bool valid=true;
        auto move=[&](int& field,int minimum,int maximum){
            if(loading)field=fields[n];else fields[n]=field;
            ++n;
            if(field<minimum || field>maximum)valid=false;
        };
        move(p.specimen,0,p.cuts.count-1);move(p.speed,0,1500);move(p.head,0,1000);move(p.tail,0,1000);
        move(p.color,0,100);move(p.level,0,100);move(p.div,0,3);move(p.source,0,3);
        move(p.loop,0,1);move(p.threshold,2,90);move(p.subOn,0,1);move(p.lockOn,0,1);
        move(p.ratio,0,8);move(p.effect,0,5);move(p.effectB,0,5);
        move(p.assignA,1,5);move(p.assignB,1,5);move(p.sweep,2,128);
        move(p.regen,0,100);move(p.motion,0,100);move(p.rare,0,1);
        for(auto& l:p.lfo){move(l.wave,0,7);move(l.rate,1,2000);move(l.depth,0,100);}
        move(p.bassHz,0,95);move(p.bass,0,100);move(p.round,0,100);move(p.ring,0,100);
        move(p.delayMs,8,1200);move(p.echo,0,100);move(p.feedback,0,100);move(p.filter,0,100);
        move(p.grainSize,9,210);move(p.density,3,100);move(p.spray,0,100);
        move(p.pitch,-24,24);move(p.rev,0,100);move(p.grain,0,100);
        return valid && n==47 && p.source!=1 && (!p.bassHz||p.bassHz>=25) &&
            (!p.effect||p.effect==p.assignA)&&(!p.effectB||p.effectB==p.assignB);
    }
};
struct Session {
    uint32 magic=0x34544d45,revision=1;
    int32 frames=0,user=0;
    Preset current{},edit{};
    Slices original{},cuts{};
    char title[128]{};
};
static_assert(sizeof(Session)==792 && sizeof(Frame)==8);
inline bool validCuts(const Slices& q,int n){
    if(q.count<1||q.count>MAXCUT||q.at[0]!=0||q.at[q.count]!=n)return false;
    for(int i=1;i<=q.count;i++)
        if(q.at[i]<q.at[i-1]+10||q.at[i]>n)return false;
    return true;
}
inline bool transfer(IBStream* stream,void* buffer,int32 bytes,bool reading){
    auto* p=static_cast<uint8_t*>(buffer);
    while(bytes>0){
        int32 n=0,m=std::min<int32>(bytes,65536);
        auto result=reading?stream->read(p,m,&n):stream->write(p,m,&n);
        if(result!=kResultOk||n<1||n>m)return false;
        p+=n;bytes-=n;
    }
    return true;
}
inline bool saveSession(IBStream* stream,Device& ui,Patch p){
    Session s;
    s.user=!ui.isBank(p);
    if(!s.current.transfer(p,false))return false;
    if(ui.custom){
        s.frames=ui.custom->size();s.original=ui.original;
        auto working=s.user?p:ui.saved;
        s.cuts=working.cuts;
        if(!s.edit.transfer(working,false))return false;
        std::memcpy(s.title,ui.fileTitle.data(),std::min(sizeof(s.title)-1,ui.fileTitle.size()));
    }
    return transfer(stream,&s,sizeof s,false)&&
        (!s.frames||transfer(stream,ui.custom->pcm.data(),s.frames*8,false));
}
inline bool restoreSession(IBStream* stream,Device& ui){
    Session s;
    if(!transfer(stream,&s,sizeof s,true)||s.magic!=Session{}.magic||s.revision!=1||
       s.frames<0||s.frames>180*SR||s.user<0||s.user>1||(!s.frames&&s.user)||
       s.title[sizeof(s.title)-1])return false;
    Patch next,edit;
    next.cuts=s.user?s.cuts:ui.bank.cues;
    if(s.frames&&(!validCuts(s.cuts,s.frames)||!validCuts(s.original,s.frames)))return false;
    if(!s.current.transfer(next,true))return false;
    std::shared_ptr<Clip> clip;
    Text title=s.title;
    if(s.frames){
        edit.cuts=s.cuts;
        if(!s.edit.transfer(edit,true))return false;
        clip=std::make_shared<Clip>();clip->cues=s.original;clip->pcm.resize(s.frames);
        if(!transfer(stream,clip->pcm.data(),s.frames*8,true))return false;
        for(auto f:clip->pcm)if(!std::isfinite(f.l)||!std::isfinite(f.r)||std::abs(f.l)>2||std::abs(f.r)>2)return false;
        edit.data=clip->pcm.data();
    }
    next.data=s.user?edit.data:ui.bank.pcm.data();
    next.menu=s.user?1:0;
    ui.invalidate();ui.panel=next;ui.saved=edit;ui.original=s.original;
    ui.custom=std::move(clip);ui.fileTitle=std::move(title);
    return true;
}
