#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <cmath>

namespace desktop {
using namespace juce;
using Box = Rectangle<float>;
using PointF = Point<float>;
inline const Colour lilac {0xffccb3ff}, paper {0xfff0f1eb}, grey {0xffafb8b6}, dark {0xff131619},
                    mint {0xffb5f7cd}, coral {0xffff998b}, slate {0xff393e43};
inline Colour rgb(uint32 c) { return Colour(c); }

inline void text(Graphics& g, String message, Box box, float size, Colour colour,
                 Justification align = Justification::centred, bool mono = false, bool thick = true) {
    auto face = mono ? "Consolas" : (thick ? "Segoe UI Black" : "Segoe UI");
    g.setFont(Font(FontOptions(face, size, mono && thick ? Font::bold : Font::plain)));
    g.setColour(colour);
    g.drawText(message, box, align, true);
}

inline void fill(Graphics& g, Box box, Colour top, Colour bottom, float rounding = 0) {
    g.setGradientFill(ColourGradient(top, box.getTopLeft(), bottom, box.getBottomLeft(), false));
    g.fillRoundedRectangle(box, rounding);
}

inline void screw(Graphics& g, float x, float y) {
    const Box hole{x-6,y-6,12,12};
    g.setColour(rgb(0xff0e1012)); g.fillEllipse(hole);
    g.setColour(rgb(0xff51565a)); g.fillEllipse(hole.reduced(1));
    g.setColour(rgb(0xff191b1e)); g.drawLine(x-3,y+3,x+3,y-3,1.8f);
}

inline void nameplate(Graphics& g) {
    auto slash = [&](float x, float y, float width, float height, float offset) {
        Path p;
        p.startNewSubPath(x,y+height);
        p.lineTo(x+offset,y);
        p.lineTo(x+width+offset,y);
        p.lineTo(x+width,y+height);
        p.closeSubPath();
        g.fillPath(p);
    };
    g.setColour(lilac);
    slash(48,30,11,30,14); slash(48,52,27,8,4); slash(54,41,23,7,3);
    slash(58,30,27,8,4); slash(79,30,12,30,14);
    text(g,"ESOTERIC INSTRUMENTS",{119,30,300,30},17,paper,Justification::centredLeft);
    text(g,"FEEDBACK MATRIX",{46,59,541,52},44,paper,Justification::centredLeft);
    g.setColour(lilac);
    for (int i=0;i<5;++i) slash(48.f+10*i,121,5,10,5);
    text(g,"STEREO MULTI-EFFECTS",{111,113,260,26},15,lilac,Justification::centredLeft,true);
}

inline void dial(Graphics& g, float x, float y, float r, float position, Colour accent,
                 bool encoder, bool hover) {
    constexpr float span = MathConstants<float>::pi * .75f;
    const auto at = [&](float distance, float angle) -> PointF {
        return {x + distance*std::sin(angle), y - distance*std::cos(angle)};
    };
    const Box b{x-r,y-r,2*r,2*r};
    for (int i=0; i<=24; ++i) {
        const float angle = encoder ? i*MathConstants<float>::twoPi/24 : -span+i*span/12;
        bool major = (i%4 == 0);
        auto p = at(r+9,angle);
        auto q = at(r+(major ? 16 : 13),angle);
        g.setColour(major ? paper : grey.withAlpha(.73f));
        g.drawLine({p,q},major?1.7f:1.05f);
    }
    const float angle = -span + span*2*position;
    if (!encoder && position > 0) {
        Path arc;
        arc.addCentredArc(x,y,r+5,r+5,0,-span,angle,true);
        g.setColour(accent.withAlpha(hover ? 1.f : .78f));
        g.strokePath(arc, PathStrokeType(2.4f, PathStrokeType::curved,PathStrokeType::rounded));
    }
    g.setColour(Colours::black.withAlpha(.38f)); g.fillEllipse(b.expanded(2).translated(0,4));
    g.setColour(rgb(0xff111315)); g.fillEllipse(b.expanded(1));
    g.setGradientFill(ColourGradient(rgb(0xff52575c),b.getTopLeft(),rgb(0xff141619),b.getBottomRight(),false));
    g.fillEllipse(b);
    for (int i=0; i<56; ++i) {
        float a = i*MathConstants<float>::twoPi / 56;
        g.setColour((i%2 ? rgb(0xff111315) : rgb(0xff686e73)).withAlpha(.68f));
        g.drawLine({at(r-6,a),at(r-1,a)},1.f);
    }
    g.setColour(rgb(0xff111215)); g.fillEllipse(b.reduced(5));
    g.setGradientFill(ColourGradient(hover?rgb(0xff565a63):rgb(0xff41464d),
                                     b.getTopLeft(),rgb(0xff24272b),b.getBottomRight(),false));
    g.fillEllipse(b.reduced(6));
    g.setColour(rgb(0xff6a7075).withAlpha(.62f)); g.drawEllipse(b.reduced(6),1.f);
    g.setColour(accent);
    if (encoder) {
        g.drawEllipse(b.reduced(r*.57f),3.f);
        g.setColour(accent.withAlpha(.12f)); g.fillEllipse(b.reduced(r*.57f));
    } else {
        g.drawLine({at(r*.36f,angle),at(r-3,angle)},r*.105f);
    }
}

inline void keycap(Graphics& g, Box b, const String& title, const String& hint,
                   bool lit, bool pressed, bool hover, Colour led = lilac, bool ready = false) {
    const bool big = b.getHeight() > 84;
    const float y = pressed ? 3.f : 0.f;
    const auto top = b.reduced(2).withTrimmedBottom(5).translated(0,y);
    g.setColour(rgb(0xff0d0f11)); g.fillRoundedRectangle(b,10);
    g.setColour(lit ? led.darker(.6f) : rgb(0xff26282e));
    g.fillRoundedRectangle(b.reduced(2),8);
    fill(g,top,lit ? led.brighter(.09f) : (hover ? rgb(0xff51565e):rgb(0xff40454d)),
              lit ? led.darker(.07f) : rgb(0xff33373d),7);
    g.setColour((lit?paper:grey).withAlpha(.32f)); g.drawRoundedRectangle(top.reduced(.5f),7,1);
    auto marker = Box(0,0,big ? 34.f : 22.f,4).withCentre({b.getCentreX(),top.getY()+(big ? 21.f : 12.f)});
    if (ready && !lit) {
        g.setColour(led.withAlpha(.12f)); g.fillRoundedRectangle(marker.expanded(4),5);
    }
    g.setColour(lit ? dark : (ready ? led : led.withAlpha(big ? .78f : .35f)));
    g.fillRoundedRectangle(marker,2);
    const auto ink = lit ? dark : (led == coral ? coral : paper);
    const auto cy = top.getCentreY() + (big ? -2.f : 5.f);
    text(g,title,{top.getX(),cy-16,top.getWidth(),32},big ? 24.f : 16.f,ink);
    if (hint.isNotEmpty())
        text(g,hint,{top.getX(),cy+16,top.getWidth(),20},13,lit ? dark : grey,Justification::centred,true);
}

inline void smallKey(Graphics& g, Box b, const String& title, bool live, bool hover, Colour colour = lilac) {
    g.setColour(live ? colour : hover ? rgb(0xff444850) : rgb(0xff2e3339));
    g.fillRoundedRectangle(b,6);
    g.setColour(live ? colour : rgb(0xff52565f)); g.drawRoundedRectangle(b.reduced(.5f),6,1);
    text(g,title,b,14,live ? dark : paper);
}
} // namespace desktop
