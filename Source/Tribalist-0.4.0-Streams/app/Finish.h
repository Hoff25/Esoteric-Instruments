// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
namespace studio {
// All colours are paired by role. A light finish reverses both the lamp and its ink.
struct Finish {
    juce::Colour bg,plate,well,field,keyface,pale,dim,mint,amber,white,faint,red;
    Finish(unsigned b,unsigned p,unsigned w,unsigned f,unsigned k,unsigned pad,unsigned d,
           unsigned a,unsigned hi,unsigned text,unsigned off,unsigned warning)
       : bg(b),plate(p),well(w),field(f),keyface(k),pale(pad),dim(d),
         mint(a),amber(hi),white(text),faint(off),red(warning){}
};
inline const Finish& finishFor(int id){
    static const Finish list[]{
        {0xff0c1622,0xff142536,0xff0c1c2a,0xff1a3145,0xff31495e,0xffdcecf4,0xffa4bdd0,0xff6cf1cb,0xffffb16d,0xfff1f8fc,0xff405d70,0xffff8070},
        {0xff98aebf,0xffe0edf7,0xfff8fcff,0xffd4e4f2,0xffbfdbf1,0xff143d72,0xff355378,0xff094ea9,0xffb0283d,0xff0f2743,0xff7595b0,0xffa21c3b},
        {0xff081330,0xff102756,0xff081736,0xff193464,0xff284374,0xffdeeeff,0xffb4caeb,0xff56dcff,0xffff957e,0xfff8fbff,0xff516c95,0xffff9697},
        {0xff9d978c,0xffeae5da,0xfffffdf7,0xffe4ddce,0xffd4cec2,0xff242322,0xff544e43,0xffa53708,0xff8c2131,0xff1c1c1b,0xff938d83,0xff9d1727},
        {0xff10100f,0xff232323,0xff161616,0xff2e2e2d,0xff424241,0xfffff2da,0xffcac5b9,0xffff8748,0xffffdc61,0xfffff7ee,0xff696866,0xffff8c81},
        {0xff8b8b88,0xfff1f1ec,0xffffffff,0xffe6e6e2,0xffd7d7d2,0xff161616,0xff484846,0xff141412,0xffb21238,0xff121211,0xff858582,0xffb21238},
        {0xff030303,0xff111112,0xff050505,0xff1c1c1d,0xff333336,0xffedeee9,0xffc7c8c0,0xffdbff4d,0xffff789b,0xfff8f8f5,0xff63645f,0xffff718e},
        {0xff040d12,0xff091a1e,0xff06161a,0xff102b2c,0xff1b3d40,0xffbdff83,0xffa4c6c1,0xff37f7bd,0xffff71bd,0xffeffff8,0xff436661,0xffff896e}
    };
    return list[juce::jlimit(0,7,id)];
}
inline juce::String finishLabel(int id){
    static const char* names[]{"After 16","Ion Blue","Ion Blue Dark","Rhythm","Rhythm Dark","Cult of 23","Cult of 23 Dark","Canopy"};
    return names[juce::jlimit(0,7,id)];
}
inline void paintSignature(juce::Graphics& g,int id,juce::Rectangle<float> r){
    const auto& p=finishFor(id);
    const auto x=r.getX(), y=r.getY();
    if(id==1||id==2){
        g.setColour(p.mint);g.fillRoundedRectangle(r,4);
        g.setColour(p.well);
        for(int i=0;i<5;++i){
            const float h=i==1?16.f:i==3?11.f:6.f;
            g.fillRoundedRectangle(x+5.f+4.8f*i,y+14-h/2,2.4f,h,1.f);
        }
    }else if(id==3||id==4){
        constexpr unsigned colours[]{0xffda3227,0xfff16c22,0xffffb323,0xfff8da53};
        for(int i=0;i<4;i++){g.setColour(juce::Colour(colours[i]));g.fillRoundedRectangle(x+8*i,y+2,6.f,24.f,1.f);}
    }else{
        g.setColour(p.mint);g.fillRoundedRectangle(r,3);
        g.setColour(p.well);
        g.setFont(juce::Font(juce::FontOptions("Segoe UI",24,juce::Font::bold)));
        g.drawText("23",r,juce::Justification::centred);
    }
}
}
