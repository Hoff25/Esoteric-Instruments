// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_audio_utils/juce_audio_utils.h>

namespace ei::app::panel {
using Ink = juce::Colour;
using Rect = juce::Rectangle<float>;
using G = juce::Graphics;
using String = juce::String;
constexpr int width = 1200, height = 668;
inline const Ink orange{0xffff813f}, cream{0xfff1ede0}, quiet{0xffafb4ad},
    dark{0xff141615}, line{0xff50534f}, cue{0xff85fada}, phosphor{0xffc7ffdb};
inline Rect box(float x, float y, float w, float h) { return {x-w/2,y-h/2,w,h}; }
inline juce::Font font(float size, bool mono = false, bool bold = true) {
    return juce::Font(juce::FontOptions(mono ? "Consolas" : "Segoe UI",
                                        size, bold ? juce::Font::bold : juce::Font::plain));
}
inline void text(G& g, const String& s, Rect r, float size, Ink colour, bool mono = false,
                 int align = juce::Justification::centred) {
    g.setColour(colour);
    g.setFont(font(size,mono));
    g.drawText(s,r,align,false);
}
inline juce::Rectangle<int> scaled(juce::Component& parent, Rect area) {
    return (area * ((float)parent.getWidth() / width)).toNearestInt();
}
inline void ramp(G& g, Rect r, Ink top, Ink bottom) {
    g.setGradientFill({top,0,r.getY(),bottom,0,r.getBottom(),false});
}
inline void led(G& g, Rect r, bool lit, Ink colour = orange) {
    g.setColour(juce::Colours::white.withAlpha(0.16f));
    g.fillRoundedRectangle(r.expanded(1).translated(0,1),r.getHeight()/2);
    g.setColour(juce::Colours::black);
    g.fillRoundedRectangle(r.expanded(1),r.getHeight()/2);
    if (lit) {
        for (auto extent : {6.0f,3.0f,1.0f}) {
            g.setColour(colour.withAlpha(0.10f));
            g.fillRoundedRectangle(r.expanded(extent),r.getHeight());
        }
    }
    g.setColour(lit ? colour : Ink(0xff343834));
    g.fillRoundedRectangle(r,r.getHeight()/2);
}
inline void faceplate(G& g) {
    const Rect all{0,0,width,height};
    ramp(g,all,Ink(0xff313432),Ink(0xff1d201f));
    g.fillRect(all);
    g.setColour(Ink(0xff444744));
    g.drawRoundedRectangle(all.reduced(3),11,1);
    g.setColour(Ink(0xff171917));
    g.drawRoundedRectangle(all.reduced(1),12,2);
    for (float x : {21.f,1179.f}) for (float y : {21.f,647.f}) {
        auto r = box(x,y,13,13);
        g.setColour(dark); g.fillEllipse(r.expanded(2));
        ramp(g,r,Ink(0xff5e605c),Ink(0xff30312f)); g.fillEllipse(r);
        g.setColour(dark);
        g.drawLine(x-3,y+3,x+3,y-3,2);
    }
    auto stripe = [&](float x,float y,float w,float h,float slant) {
        juce::Path p;
        p.startNewSubPath(x,y+h); p.lineTo(x+slant,y); p.lineTo(x+w+slant,y);
        p.lineTo(x+w,y+h); p.closeSubPath(); g.fillPath(p);
    };
    g.setColour(orange);
    stripe(51,32,12,30,15); stripe(65,32,26,8,4);
    stripe(58,43,23,7,3.5f); stripe(52,54,24,8,4);
    stripe(80,32,12,30,15);
    for (int i=0;i<5;++i) stripe(53+10.f*i,126,5,10,5);
    text(g,"ESOTERIC INSTRUMENTS",{120,27,370,39},18,cream,false,juce::Justification::centredLeft);
    g.setColour(cream);
    g.setFont(juce::Font(juce::FontOptions("Segoe UI Black",52,juce::Font::plain)));
    g.drawText("ACID CORE",50,60,470,60,juce::Justification::centredLeft,false);
    text(g,"BASS SEQUENCER",{114,119,330,24},17,orange,true,juce::Justification::centredLeft);
    for (auto y : {161,343}) {
        g.setColour(line); g.drawHorizontalLine(y,48,1152);
        g.setColour(dark); g.drawHorizontalLine(y+1,48,1152);
    }
    for (int i=0;i<4;++i) {
        g.setColour(i%2==0 ? orange : quiet);
        g.fillRect(54+280*i,514,252,3);
    }
}
inline void rotary(G& g, float x, float y, float radius, float position, bool accent,
                   bool encoder, bool hover) {
    const float sweep = juce::MathConstants<float>::pi * (encoder ? 1.f : 0.75f);
    const int ticks = encoder ? 32 : 24;
    auto radial = [&](float angle, float from, float to, float weight, Ink colour) {
        const float dx = std::sin(angle), dy = -std::cos(angle);
        g.setColour(colour);
        g.drawLine(x+dx*from,y+dy*from,x+dx*to,y+dy*to,weight);
    };
    const float angle = sweep * (2*position - 1);
    for (int i=0; i<=ticks; ++i) {
        const float a = sweep * (2.f*i/ticks-1);
        const bool major = i%4==0;
        radial(a,radius+6,radius+(major?14:10),major?2.1f:1.2f,
               !encoder && a<=angle && accent ? orange : (major ? cream : quiet));
    }
    const auto outer = box(x,y,2*radius,2*radius);
    for (float k : {9.f,6.f,4.f})
        { g.setColour(juce::Colours::black.withAlpha(0.18f)); g.fillEllipse(outer.expanded(k).translated(0,5)); }
    g.setColour(Ink(0xff0a0a0a));
    g.fillEllipse(outer.expanded(2));
    ramp(g,outer,hover ? Ink(0xff939993) : Ink(0xff696d66),Ink(0xff131412));
    g.fillEllipse(outer);
    for (int i=0;i<68;++i)
        radial(i*juce::MathConstants<float>::twoPi/68,radius-7,radius-0.8f,1.6f,Ink(0x9a090a09));
    auto cap = outer.reduced(6);
    g.setColour(Ink(0xff131513)); g.fillEllipse(cap.expanded(1));
    ramp(g,cap,Ink(0xff777b75),Ink(0xff252826)); g.fillEllipse(cap);
    cap.reduce(1.7f,1.7f);
    ramp(g,cap,Ink(0xff494c48),Ink(0xff272925)); g.fillEllipse(cap);
    if (encoder) {
        g.setColour(hover ? cream : orange);
        g.drawEllipse(cap.reduced(10),3.7f);
    } else {
        const float from = radius*0.36f;
        radial(angle,from-2,radius-1,8,Ink(0xff161715));
        radial(angle,from,radius-2,5.5f,accent?orange:cream);
    }
}
inline void key(G& g, juce::Button& b, bool lit, bool hover, bool down,
                bool step=false, bool playing=false, const String& note={}, bool slide=false) {
    const auto area = b.getLocalBounds().toFloat();
    auto r = area.reduced(4);
    auto h = r.getHeight();
    const float s = step ? h/85.f : h/60.f;
    const bool warm = lit && step;
    const auto ink = warm ? dark : cream;
    if (step && (b.getToggleState() || b.hasKeyboardFocus(false))) {
        g.setColour(orange);
        g.drawRoundedRectangle(r.expanded(2.5f),8,2);
    }
    g.setColour(Ink(0xff0d0e0d));
    g.fillRoundedRectangle(r.expanded(1),6);
    if (!down) r.removeFromBottom(4*s);
    else r.removeFromTop(3*s);
    auto top = warm ? Ink(0xffffa468) : Ink(0xff4c504d);
    ramp(g,r,hover ? top.brighter(0.13f) : top,warm ? Ink(0xffec6c31) : Ink(0xff323532));
    g.fillRoundedRectangle(r,5);
    g.setColour(juce::Colours::white.withAlpha(0.18f)); g.drawRoundedRectangle(r.reduced(1),5,1);
    const auto cx = r.getCentreX(), cy = r.getCentreY();
    if (step) {
        text(g,b.getButtonText(),box(cx,cy-20*s,r.getWidth(),24*s),18*s,ink,true);
        led(g,box(cx,cy,26*s,5*s),playing,cue);
        if (!slide) text(g,note,box(cx,cy+21*s,r.getWidth(),20*s),17*s,ink,true);
        else {
            text(g,note,box(cx-5*s,cy+21*s,r.getWidth(),20*s),16*s,ink,true);
            g.setColour(ink);
            g.drawArrow({cx+9*s,cy+21*s,cx+20*s,cy+21*s},2*s,8*s,5*s);
        }
    } else {
        led(g,box(cx,cy-14*s,20*s,4*s),lit,b.getComponentID()=="stop" ? cue : orange);
        text(g,b.getButtonText(),box(cx,cy+7*s,r.getWidth(),27*s),18*s,
             b.isEnabled() ? cream : quiet);
    }
}
struct Key final : juce::TextButton {
    Key() = default;
    explicit Key(const String& name) : juce::TextButton(name) {}
    bool lit=false, step=false, playing=false, slide=false;
    String note;
    void display(bool on, bool current=false, const String& pitch={}, bool glide=false) {
        if (lit==on && playing==current && note==pitch && slide==glide) return;
        lit=on; playing=current; note=pitch; slide=glide; repaint();
    }
    void paintButton(G& g, bool hover, bool down) override {
        key(g,*this,lit,hover,down,step,playing,note,slide);
    }
};
struct Slide final : juce::ToggleButton {
    Slide() : juce::ToggleButton("SLIDE") {}
    void paintButton(G& g, bool hover, bool down) override { key(g,*this,getToggleState(),hover,down); }
};
struct SmallKey final : juce::TextButton {
    void paintButton(G& g, bool hover, bool down) override {
        auto r = getLocalBounds().toFloat().reduced(1);
        g.setColour(down ? orange : (hover ? line : dark)); g.fillRoundedRectangle(r,4);
        g.setColour(line); g.drawRoundedRectangle(r,4,1);
        panel::text(g,getButtonText().toUpperCase().replace("EB2","Eb2"),r,0.51f*r.getHeight(),down?dark:(isEnabled()?cream:quiet),true);
    }
};
}
