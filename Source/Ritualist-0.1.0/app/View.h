#pragma once
#include "Station.h"
namespace stamp {
namespace ui {
const Colour base(0xff111416),panel(0xff1b2024),key(0xff2a3035),line(0xff353b3e),ink(0xfff3efe3),
    dim(0xffaeb7b9),faint(0xff78848a),orange(0xffffa564),mint(0xff82e5c4),red(0xffff776f);
const Colour colours[]={Colour(0xffff9862),Colour(0xffffc768),Colour(0xffdfdf80),Colour(0xff9edb8e),
                       Colour(0xff74ddc9),Colour(0xff7ac4ed),Colour(0xffafa3ef),Colour(0xffeb9bbd)};
struct Draw {
    Graphics& g;
    Station& s;
    void area(Rect b,String id){s.zones.push_back({b,id});}
    void box(Rect b,Colour c,float r=5){
        g.setColour(c);if(r)g.fillRoundedRectangle(b.toFloat(),r);else g.fillRect(b);
    }
    void edge(Rect b,Colour c,float size=1,float radius=5){
        g.setColour(c);g.drawRoundedRectangle(b.toFloat().reduced(.6f),radius,size);
    }
    void text(Rect b,String label,Colour c=ink,float h=15,int align=Justification::centred,
              bool bold=false,float spacing=0){
        auto f=Font(FontOptions("Segoe UI",h,bold?Font::bold:Font::plain)).withExtraKerningFactor(spacing);
        g.setFont(f);g.setColour(c);g.drawFittedText(label,b,align,1,.80f);
    }
    void button(Rect b,String id,String name,Colour fg=ink,Colour fill=key,float h=15){
        area(b,id);box(b,s.hover==id?fill.brighter(.13f):fill);text(b.reduced(4,0),name,fg,h,Justification::centred,true);
    }
    void drag(Rect b,String id,String label,Colour fill,Colour fg){
        area(b,id);box(b,s.hover==id?fill.brighter(.15f):fill,6);
        for(int i=0;i<6;i++)box({b.getX()+12+i%2*5,b.getCentreY()-7+i/2*6,2,2},fg,1);
        text(b.withTrimmedLeft(18),label,fg,15,Justification::centred,true);
    }
    void wave(Rect b,const Audio& audio,Colour color,int left=0,int right=99999){
        int n=int(audio.size());
        for(int x=0;x<b.getWidth();++x){
            int a=int(int64(x)*n/b.getWidth()),z=std::min(n,std::max(a+1,int(int64(x+1)*n/b.getWidth())));
            float peak=0;
            for(int j=a;j<z;++j)peak=std::max({peak,std::abs(audio[j].l),std::abs(audio[j].r)});
            int y=std::min(b.getHeight()/2,roundToInt(peak*b.getHeight()*.7f));
            g.setColour(x<left||x>=right?line:y?color:color.withAlpha(.25f));
            g.drawVerticalLine(b.getX()+x,float(b.getCentreY()-y),float(b.getCentreY()+y+1));
        }
    }
};
}
void Station::paint(Graphics& g){
    using namespace ui;
    constexpr int L=Justification::centredLeft,R=Justification::centredRight,C=Justification::centred;
    Draw d{g,*this};zones.clear();g.fillAll(base);
    // Header and transport
    for(int i=0;i<4;i++){
        int h=16+((i*3+1)%5)*6;
        d.box({21+9*i,41-h/2,6,h},i==3?ink:orange,2);
    }
    d.text({69,10,170,36},"RITUALIST",ink,28,L,true,.05f);
    d.text({70,44,156,18},"ESOTERIC INSTRUMENTS",dim,11,L,true,.09f);
    d.button({246,17,112,44},"play",playing?"Playing":"Play",base,playing?mint:orange,18);
    d.button({365,17,66,44},"stop","Stop",ink,key);
    d.button({438,17,92,44},"tap",armed?"Armed":"Tap in",armed?base:red,armed?red:key);
    d.box({547,17,125,44},panel);d.area({547,17,125,44},"bpm");
    d.text({558,17,62,43},String(kit.bpm),ink,25,C,true);
    d.text({618,18,44,43},"BPM",dim,13,L,true,.05f);
    if(hover=="bpm")d.edge({547,17,125,44},orange);
    d.button({701,20,76,38},"undo","Undo",past.empty()?faint:ink);
    d.button({783,20,76,38},"redo","Redo",future.empty()?faint:ink);
    d.button({881,20,84,38},"open","Open");
    d.button({971,20,84,38},"save",dirty?"Save *":"Save");
    d.button({1063,20,101,38},"guide",guide<0?"Guide  ?":"Close guide",guide<0?mint:base,guide<0?key:mint);
    d.box({0,77,W,1},line,0);
    // Bar strip
    d.text({21,89,44,32},"BAR",dim,14,L,true,.05f);
    int progress=playing?player.loop.clock.load():-1;
    int liveStep=progress>=0?progress/10000:-1;
    for(int i=0;i<4;i++){
        Rect btn{68+i*39,89,34,32};
        d.button(btn,"page"+String(i),String(i+1),i==page?base:i<kit.bars?ink:faint,i==page?ink:i<kit.bars?key:panel);
        if(liveStep>=0&&liveStep/16==i)d.box({btn.getX()+6,124,22,3},orange,1);
    }
    d.button({231,89,36,32},"remove","-",kit.bars==1?faint:ink,key,21);
    d.button({273,89,36,32},"add","+",kit.bars==4?faint:ink,key,20);
    d.button({gridX,89,111,32},"duplicate","Duplicate",kit.bars<4?ink:faint);
    d.button({449,89,104,32},"clearBar","Clear bar");
    d.button({559,89,104,32},"clearLane","Clear row");
    d.button({669,89,122,32},"lift","Lift rhythm",drop==rows?base:mint,drop==rows?mint:key);
    d.button({797,89,116,32},"slicer","Open Slicer",orange,key);
    d.text({915,89,75,32},"TAILS",dim,13,C,true,.08f);
    d.button({990,89,83,32},"cut","Cut",kit.tight?base:dim,kit.tight?mint:key);
    d.button({1079,89,85,32},"spill","Spill",kit.tight?dim:base,kit.tight?key:mint);
    d.text({24,133,203,22},"PADS   /   "+String(bank.size())+" SOUNDS",dim,12,L,true,.10f);
    d.text({247,133,72,22},"MUTE   SOLO",dim,12,C,true);
    for(int j=0;j<16;++j){
        bool here=liveStep==page*16+j;
        int x=stepX(j);
        if(here)d.box({x,133,46,22},orange,4);
        d.text({x,132,46,22},String(j+1).paddedLeft('0',2),here?base:j%4?dim:ink,14,C,true);
    }
    for(int i=0;i<rows;++i){
        auto& t=kit.lane[i];auto c=colours[i];int y=rowY(i);
        bool active=kit.audible(i);
        String id(i);
        if(i==row)d.box({12,y-2,1160,46},c.withAlpha(.09f),6);
        d.button({20,y+1,41,39},"hear"+id,String(i+1),base,i==flash?ink:c,17);
        Rect b{67,y+1,141,39};
        d.box(b,hover=="bank"+id?key:i==row?c.withAlpha(.12f):panel);
        d.area(b,"bank"+id);
        d.text({76,y,110,40},t.sample?title(pathOf(t.sample)):"Choose WAV",i==row?c:ink,15,L,true);
        g.setColour(dim);g.drawLine(192,float(y+19),196,float(y+23),1.25f);
        g.drawLine(196,float(y+23),200,float(y+19),1.25f);
        d.button({212,y+1,29,39},"file"+id,"+",dim,key,19);
        d.button({250,y+1,32,39},"mute"+id,"M",t.mute?base:dim,t.mute?red:key,13);
        d.button({286,y+1,32,39},"solo"+id,"S",t.solo?base:dim,t.solo?mint:key,13);
        for(int j=0;j<16;j++){
            auto hit=t.hit[page*16+j];int x=stepX(j);
            bool playingHere=liveStep==page*16+j;
            bool pointed=hover=="step"&&hoverRow==i&&whichStep(getMouseXYRelative().x)==j;
            Rect slot{x,y+1,46,39};
            Colour fill=hit?(active?c:c.withAlpha(.32f)):((j/4)%2?Colour(0xff252c31):Colour(0xff2b3136));
            if(hit==2&&active)fill=fill.interpolatedWith(Colours::white,.30f);
            if(playingHere||pointed)fill=fill.brighter(.18f);
            d.box(slot.translated(0,2),Colour(0xff0b0e11));
            d.box(slot,fill);
            if(hit){
                d.box({x+10,y+28,26,3},base.withAlpha(.67f),1);
                if(hit==2)d.box({x+10,y+20,26,3},base.withAlpha(.67f),1);
            }else{
                d.box({x+21,y+19,4,4},j%4?Colour(0xff41494d):Colour(0xff697378),2);
            }
            if(playingHere||pointed)d.edge(slot,playingHere?orange:ink,1.6f);
        }
        if(drop==i)d.edge({14,y-2,1156,45},orange,2);
    }
    d.area({gridX,gridY,834,gapY*8},"step");
    // Selected sound
    auto& t=kit.lane[row];auto c=colours[row];
    d.box({16,550,1152,108},panel,9);
    d.box({16,562,4,84},c,2);
    d.text({33,561,193,25},String(row+1)+"   "+(t.sample?title(pathOf(t.sample)):"No sample"),c,17,L,true);
    d.button({32,597,38,44},"prev","<",ink,key,18);
    d.button({76,597,103,44},"preview","Audition",c);
    d.button({185,597,38,44},"next",">",ink,key,18);
    d.text({244,561,170,23},"SAMPLE TRIM",dim,12,L,true,.08f);
    d.text({409,561,122,23},String(t.duration())+" ms",c,14,R,true);
    d.box({240,590,295,54},base);
    if(t.sample){
        int a=roundToInt(287.f*t.start/t.duration()),b=roundToInt(287.f*(t.start+value("length"))/t.duration());
        d.wave({244,593,287,45},t.sample->data,c,a,b);
        d.box({243+a,591,2,52},c,0);d.box({530-(287-b),591,2,52},c,0);
        d.box({240+a,590,9,10},ink,2);d.box({239+b,634,9,10},ink,2);
        d.area({237+a,588,15,29},"trimIn");d.area({236+b,617,15,29},"trimOut");
    }
    auto fieldBox=[&](int i,String id,String name,String unit){
        int x=551+i*101;
        d.text({x,561,92,23},name,dim,12,C,true,.06f);
        d.button({x,590,93,53},id,String(value(id))+unit,ink,field==id?base:key,17);
        if(hover==id)d.edge({x,590,93,53},c);
    };
    fieldBox(0,"db","LEVEL"," dB");fieldBox(1,"pitch","PITCH"," st");
    fieldBox(2,"start","START"," ms");fieldBox(3,"length","LENGTH"," ms");
    d.button({960,562,191,35},"reverse",t.reverse?"Reverse   ON":"Reverse",t.reverse?base:ink,t.reverse?c:key);
    d.drag({960,605,191,38},"sendHit","Drag hit to Slicer B",Colour(0xff303c38),mint);
    // Finished loop
    d.box({16,669,1152,79},panel,9);
    d.text({32,678,226,26},String(kit.bars)+(kit.bars==1?" bar":" bars")+"   /   "+String(kit.frames()/48000.,3)+" s",ink,18,L,true);
    bool baked=ready==revision&&rendered.audio;
    bool warning=baked&&(rendered.ghosts||rendered.misses);
    auto info=!baked?String("Updating..."):!rendered.hits?String("Paint a step to begin"):
              String(rendered.hits)+(rendered.hits==1?" hit   /   ":" hits   /   ")+(warning?String(rendered.ghosts)+" extra, "+String(rendered.misses)+" missed":String("Slicer matches"));
    d.text({32,705,197,29},info,warning?orange:mint,14,L,true);
    Rect wave{242,681,554,55};d.box(wave,base,5);
    if(baked){
        d.wave(wave.reduced(2),*rendered.audio,ink);
        for(int j=0;j<kit.steps();j++){
            int x=wave.getX()+wave.getWidth()*j/kit.steps(),n=wave.getWidth()*(j+1)/kit.steps()-wave.getWidth()*j/kit.steps();
            if(j%4==0)d.box({x,683,1,50},line,0);
            if(rendered.pattern[j]||rendered.detected[j])d.box({x+1,732,n-2,3},rendered.pattern[j]==rendered.detected[j]?mint:orange,1);
        }
        if(progress>=0)d.box({wave.getX()+int(wave.getWidth()*double(progress)/(kit.steps()*10000)),681,2,55},orange,0);
    }
    d.area(wave,"transfer");
    d.drag({813,686,195,46},"transfer","Drag loop to Slicer A",orange,base);
    d.button({1017,686,134,46},"export","Export WAV",ink,key,15);

    if(guide>=0){
        d.text({22,757,85,36},String(guide+1)+"  /  11",mint,15,L,true);
        d.text({102,757,852,36},noticeTicks?status:helpText(guide),ink,16,L,true);
        d.button({967,758,89,34},"prevHelp","Back",guide?ink:faint);
        d.button({1063,758,101,34},"nextHelp",guide==10?"Done":"Next",base,mint);
        const Rect focus[]={{16,157,226,380},{329,157,839,380},{329,157,839,380},
          {240,10,296,58},{16,157,226,380},{234,552,723,99},{15,82,433,45},{664,83,133,44},{915,82,254,45},
          {809,680,204,58},{956,600,200,48}};
        d.edge(focus[guide],mint,1.5f);
    }else{
        d.button({18,759,192,33},"device",player.online?player.name:"Choose output",player.online?dim:red,panel,13);
        d.button({216,759,97,33},"volume","Vol  "+String(value("volume"))+"%",ink,panel,14);
        d.box({323,770,46,9},line,2);d.box({323,770,roundToInt(46*meter),9},meter>.9f?orange:mint,2);
        String tip="Click to place a hit.  Shift = accent.  Right-drag erases.  Space plays.  F1 opens the guide.";
        if(hover=="lift")tip="Drop a loop here. Its attacks replace row "+String(row+1)+" across "+String(kit.bars)+" bar(s). Tempo and sample stay. Ctrl+Z undoes.";
        else if(hover=="slicer")tip="Open a fresh Slicer window. Click Drums and set A to 1/16 at "+String(kit.bpm)+" BPM.";
        else if(hover=="save"||hover=="open")tip=document+"   /   A .ritualist file stores steps, edits and WAV paths. Keep the samples in place.";
        else if(hover=="transfer")tip="Drag onto A in Slicer. Choose Drums first, then 1/16 at "+String(kit.bpm)+" BPM. The drop replaces A.";
        else if(hover=="sendHit")tip="Drag this trimmed sound onto Slicer's B lane. Set B to One hit. Use Export WAV to keep a full loop.";
        else if(hover=="tap"||armed)tip="Tap in writes keys 1 to 8 at the nearest step. Hold Shift to accent. Stop disarms.";
        else if(hover.startsWith("bank")||hover.startsWith("file"))tip="Click a name to swap sounds or drop up to 8 WAVs on rows. Steps stay in place.";
        else if(hover=="cut"||hover=="spill"||warning)tip="Slicer check at 1/16, Gate -60 dB. Cut tails to remove extra hits. Trim the start of missed hits.";
        else if(hover=="trimIn"||hover=="trimOut")tip="Drag the top handle for the start and the bottom handle for the end of the hit.";
        else if(hover=="volume")tip="Volume only affects monitoring. Export uses the row levels and trims peaks above 96%.";
        else if(numeric(hover))tip="Click to type. Drag vertically or use the wheel. Hold Shift for precision. Right-click resets.";
        else if(hover=="export")tip="One pass at 48 kHz, stereo PCM16. Muted rows are omitted. Solo and tail settings are included.";
        else if(hover=="duplicate"||hover=="add"||hover=="remove")tip="Duplicate copies this bar to the end. Minus hides the last bar. Plus adds or restores one.";
        else if(hover=="preview"||hover=="reverse")tip="Audition plays just this sound. Reverse flips the trimmed region before playback.";
        else if(baked&&rendered.trim<1)tip="Peak trim on the full loop: "+String(Decibels::gainToDecibels(rendered.trim),1)+" dB. Lower row levels for more headroom.";
        d.text({385,755,775,40},noticeTicks?status:tip,noticeTicks?orange:dim,15,L,false);
    }
}
}
