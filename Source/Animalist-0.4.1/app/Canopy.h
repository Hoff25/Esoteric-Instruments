// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <algorithm>
#include <cmath>

namespace studio::canopy {
// The front-panel print is an original 560 x 52 pixel composition. Rasterize
// once on the message thread. No timers, downloads or animated backdrops.
class Print {
    using C=unsigned;
    static constexpr int W=560,H=52;
    std::array<C,W*H> a{};
    unsigned seed=0x9ca5c718u;
    int roll(int n){seed=1664525u*seed+1013904223u;return int((seed>>8)%unsigned(n));}
    static C fade(C a,C b,double u){
        const int t=std::clamp(int(256.*u),0,256);
        C result=0;
        for(int i:{0,8,16})result|=(((((a>>i)&255)*(256-t)+((b>>i)&255)*t)>>8)<<i);
        return result;
    }
    void px(int x,int y,C col){if(x>=0&&y>=0&&x<W&&y<H)a[size_t(y*W+x)]=col;}
    void box(int x,int y,int w,int h,C c){
        for(int b=std::max(0,y);b<std::min(H,y+h);++b)
            for(int j=std::max(x,0);j<std::min(W,x+w);++j)px(j,b,c);
    }
    void line(int x,int y,int u,int v,C col) {
        const int n=std::max({std::abs(u-x),std::abs(v-y),1});
        for(int i=0;i<=n;++i)px(x+int(std::round(double(i*(u-x))/n)),y+int(std::round(double(i*(v-y))/n)),col);
    }
    void disk(int x,int y,int rx,int ry,C col){
        for(int j=-ry;j<=ry;++j){
            int span=int(rx*std::sqrt(std::max(0.,1.-double(j*j)/(ry*ry)))+.42);
            box(x-span,y+j,2*span+1,1,col);
        }
    }
    void star(int x,int y,C c){
        box(x-1,y,3,1,c);box(x,y-2,1,5,c);px(x,y,0xfffce4);
    }
    void sunset(){
        for(int y=0;y<H;++y)for(int x=0;x<W;++x){
            double t=std::hypot((x-305)*.37,y-33.);
            auto col=fade(0x29185e,0x141638, t/62.);
            col=fade(col,0x8c367e,(58.-t)/33.);
            col=fade(col,0xff5d96,(30.-t)/20.);
            px(x,y,col);
        }
        for(int i=0;i<150;++i){int x=roll(W),y=roll(26);px(x,y,roll(3)?0x9b69b4:0xf8d0b1);}
        star(242,9,0xff90c1);star(350,16,0xffafad);star(279,5,0xbf8cf7);
        for(int i=0;i<65;++i){
            int x=150+roll(270),y=14+roll(20),n=roll(26)+2;
            if(std::abs(x-305)>86)continue;
            box(x,y,n,1,fade(a[size_t(y*W+x)],0xff94a1,.16+roll(4)*.08));
        }
        for(int j=-18;j<=18;++j){
            if(j==1||j==5||j==8||j==11||j==12||j==15||j==16)continue;
            const int r=int(std::sqrt(324-j*j)+.44);
            box(305-r,25+j,2*r+1,1,fade(0xffee8c,0xff3184,(j+18)/29.));
        }
        for(int layer=0;layer<3;++layer) {
            double ridge=0.;
            for(int x=0;x<W;++x) {
                ridge=ridge*.81+(roll(9)-4)*.24;
                const double dist=std::abs(x-306.);
                const int y=int(33+layer*3+ridge+std::sin(.087*x+layer*5)*3.
                             +std::cos(.135*x+layer*2)*2.-std::min(17.,dist*.161));
                const C c=layer==0?0x64337b:layer==1?0x352264:0x102e52;
                box(x,y,1,H-y,c);
                if(layer && roll(4)==1)disk(x,y-1,roll(4)+1,roll(3)+1,c);
            }
        }
        for(int y=38;y<H;++y){
            const int half=13+(y-38)*4+roll(6),m=304+int(5*std::sin(y*.60));
            box(m-half,y,2*half,1,fade(0x228798,0x103044,(y-38)/12.));
            for(int i=0;i<8;i++){
                const int x=m-half+roll(2*half);
                box(x,y,roll(7)+1,1,roll(3)==0?0x2daca8:0x18668b);
            }
            box(301+roll(6)-3,y,roll(10)+2,1,fade(0xffb889,0xb64496,(y-38)*.071));
        }
        for(int j=0;j<4;++j){
            int x=267+j*6,y=19-2*(j%3);
            px(x,y,0x37214b);px(x+1,y+1,0x37214b);px(x+2,y,0x37214b);
        }
    }
    void frond(int x,int y,int dx,int dy,int arch,C spine,C leaf,int size){
        const int n=std::max(std::abs(dx),std::abs(dy))+1;
        const int side=dx>0?1:-1;
        int lastX=x,lastY=y;
        for(int i=1;i<=n;++i) {
            double t=double(i)/n;
            int u=x+int(dx*t),v=y+int(dy*t-4*arch*t*(1-t));
            int len=int(size*std::sin(3.14*std::pow(t,.80)));
            if((i%3)!=0&&len>0){
                line(u,v,u+side*(len/2),v+len,leaf);
                if(i%3==1)line(u,v,u+side*(len/2+1),v+len-1,leaf);
                if(!(i%2))line(u,v,u+side*len/2,v-len/2,leaf);
            }
            line(lastX,lastY,u,v,spine);
            lastX=u;lastY=v;
        }
    }
    void palm(int x,int y,int k,int side,C dark,C light){
        for(int b=y;b<53;++b) {
            const double t=double(b-y)/(53-y);
            int u=x+int(k*side*t*t*.6);box(u,b,k/9+1,1,dark);
            if(b%4)px(u,b,light);
        }
        for(int s:{-1,1}){
            frond(x,y,s*k,k/4,k/3,light,dark,k/3);
            frond(x,y,s*(k*2/3),-k/3,k/4,light,dark,k/4);
            frond(x,y,s*(k/2),2*k/3,k/8,light,dark,k/4);
        }
    }
    void waterfall(int x,int y,int width){
        for(int i=0;i<width;++i){
            auto c=roll(4)==0?0x7affdd:roll(2)?0x22b4b1:0x27669c;
            for(int j=y;j<=46;++j)px(x+i,j,fade(c,0xd4e7fd,roll(4)==1?.39:0.));
        }
        for(int i=0;i<18;i++)disk(x+roll(width+8)-4,46+roll(4),2+roll(4),1+roll(2),roll(2)?0x27aaa5:0x3eccc1);
    }
    void forest(){
        palm(251,27,10,1,0x162749,0x224463);
        palm(349,24,13,-1,0x192344,0x433567);
        for(int side:{-1,1}){
            for(int i=0;i<243;++i) {
                int x=304+side*(38+i);
                int y=43-std::min(20,i/3)+int(std::sin(i*.18)*2);
                box(x,y,1,H-y,0x073139);
                if(i%4==0){
                    disk(x,y,5+roll(7),3+roll(4),0x095050);
                    disk(x,y-1,5+roll(5),1+roll(2),0x15766a);
                    disk(x,y+3,4+roll(4),3,0x09373b);
                }
            }
        }
        waterfall(232,32,8);waterfall(243,34,2);waterfall(371,31,5);
        for(int i=0;i<120;++i){
            int x=roll(W);
            if(std::abs(x-304)<40)continue;
            int y=44+roll(10);int w=7+roll(7);
            disk(x,y,w,roll(6)+2,0x081d2b);
            box(x-w/2,y-2,w/2,1,0x17606a);
        }
        palm(205,16,31,-1,0x071d2a,0x14625d);
        palm(227,22,17,-1,0x072331,0x125552);
        palm(387,13,28,1,0x061d2b,0x105453);
        palm(409,19,21,1,0x071727,0x0d4047);
        for(int x=0;x<W;x++){
            const int d=std::abs(x-304);
            if(d<95)continue;
            int y=std::max(0,35-(d-95)/2)+roll(3);
            box(x,y,1,H-y,0x071321);
        }
        for(int i=0;i<205;++i){
            int x=roll(W),d=std::abs(x-304);
            if(d<83)continue;
            int len=std::min(19,(d-83)/4);
            disk(x,roll(len+1)-3,4+roll(9),2+roll(5),roll(3)==0?0x0a3340:0x061828);
        }
        // Lianas and small dangling leaves frame the clearing.
        for(int x:{12,26,158,168,177,188,193,213,218,395,406,419,431,446,459,508,526,535,553}){
            int end=9+roll(24);
            for(int y=0;y<end;++y){
                int j=x+int(std::sin(y*.31)*1.6);
                px(j,y,0x17504a);
                if(y%4==1){int s=roll(2)?1:-1;line(j,y,j+3*s,y-1,0x178476);line(j+s,y+1,j+3*s,y-1,0x108265);}
            }
            if(x%2)box(x,end,1,2,0x62ffc4);
        }
    }
    void leaf(int x,int y,int dx,int dy,int width,C c,C lit){
        const int n=std::max(std::abs(dx),std::abs(dy))+1;
        for(int i=1;i<=n;++i){
            const double t=double(i)/n;
            int w=int(std::sin(t*3.14)*width+.5);
            if(i%6==4 && w>3)w-=2;
            int u=x+int(dx*t),v=y+int(dy*t-2*std::sin(t*3.14));
            int a1=-dy*w/n,b1=dx*w/n;
            line(u-a1,v-b1,u,v,c);
            line(u,v,u+a1,v+b1,fade(c,lit,.38));
            px(u,v,lit);
        }
    }
    void orchid(int x,int y){
        for(int i=0;i<3;i++) {
            disk(x+(i-1)*2,y+int(i!=1),2,1,i==1?0xff8ad4:0xd32992);
            px(x+(i-1)*2,y,0xff6694);
        }
        box(x-1,y+1,3,2,0xff356d);px(x,y+1,0xffef87);
    }
    void undergrowth(){
        for(int x:{2,34,73,125,155,181,203,220,247,261,356,375,401,419,442,461,505,534,558}){
            int dir=x<300?1:-1;
            for(int j=0;j<7;j++){
                int length=6+roll(14);
                if(x>230 && x<375)length=5+roll(9);
                leaf(x,54,dir*(roll(33)-12),-length,2+roll(4),
                     j%2?0x063635:0x075055,j%2?0x0b9175:0x15c795);
            }
        }
        for(int x:{-7,146,193,201,415,448,535,565}){
            int s=x>300?-1:1;
            frond(x,48,s*(16+roll(19)),-3,9,0x24d995,0x078a70,7);
            frond(x,52,s*(12+roll(11)),-2,7,0x119479,0x095855,6);
        }
        for(int x:{8,162,183,221,263,391,428,539,554})orchid(x,37+roll(13));
        for(int x:{0,25,136,155,160,169,179,187,190,420,427,491,514,524,535,557}){
            int dir=x>310?-1:1;
            leaf(x,-4,dir*(5+roll(13)),10+roll(13),4+roll(3),0x095044,0x19b582);
        }
        for(int x:{140,171,183,219,247,355,366,429,448,457,480,533,545}){
            int y=roll(34)+8;
            px(x,y,0xbffc68);if(x%2)box(x+1,y+2,1,1,0x12d4bd);
        }
    }
    void frog(){
        // A red-eyed amphibian on a broad, bowed leaf.
        leaf(538,54,-91,-10,8,0x064944,0x00b58c);
        line(447,44,489,42,0x50e872);
        line(489,42,531,50,0x09d887);
        disk(494,33,22,10,0x061924);
        disk(496,30,18,11,0x008577);
        disk(495,28,17,9,0x1ac87e);
        disk(491,30,16,5,0x054659);
        disk(484,33,15,6,0x4ca796);
        disk(479,32,12,4,0xc0df89);
        disk(505,36,13,7,0x062336);
        disk(506,35,12,6,0x036b6b);
        disk(507,33,10,5,0x2ad884);
        disk(508,34,6,3,0x06827a);
        line(510,40,520,45,0x36b09d);
        for(int i=0;i<3;++i)disk(518+i*3,45+i,2,1,0xff8049);
        disk(478,20,7,8,0x073849);disk(478,19,6,7,0x94f765);
        disk(478,19,5,5,0x172039);disk(477,19,4,4,0xe64267);
        box(476,16,2,6,1);px(475,17,0xffffa6);
        disk(483,26,17,9,0x062332);
        disk(483,25,16,8,0x009879);
        disk(482,23,15,6,0x1bc67b);
        disk(480,22,12,4,0x83f459);
        box(466,27,19,2,0xe6fc8a);
        line(468,29,482,31,0xc7eb77);
        box(469,26,2,1,0x00353c);
        line(466,29,473,30,0x03373b);line(473,30,484,29,0x03373b);
        disk(489,19,10,10,0x042638);
        disk(489,18,9,9,0x1bcd84);
        disk(489,18,8,8,0xbffc5b);
        disk(489,19,7,7,0x182137);
        disk(489,19,6,6,0xfc4569);
        disk(488,18,5,5,0xff7c42);
        disk(488,19,2,5,0x1f102c);box(486,15,2,2,0xfff9cd);px(490,21,0xffd26e);
        for(int j=0;j<4;++j)box(491+j*3,28+roll(3),2,1,0xc0fe5d);
        for(int i=0;i<5;++i){
            line(486+i,32,491+i,38,i==0?0x0c5d64:0x0a9776);
            line(491+i,38,478+i,42,i==0?0x16b672:0x09b685);
        }
        line(490,32,496,38,0xc2f656);line(496,38,484,42,0x72e96e);
        for(int j=0;j<3;++j) {
            line(480,42,472+j*4,45+(j%2),0xff8b44);
            disk(472+j*4,45+(j%2),2,1,0xff8145);
        }
        for(int j:{501,506,509,515})px(j,30+roll(4),0xc9ff76);
    }
    // Five-bit letterforms for the silkscreen.
    using Glyph=std::array<int,7>;
    static Glyph glyph(char c){
        switch(c){
            case 'M':return {17,27,21,21,17,17,17};
            case 'N':return {17,25,25,21,19,19,17};
            case 'T':return {31,31,4,4,4,4,4};
            case 'R':return {30,17,17,30,20,18,17};
            case 'I':return {31,4,4,4,4,4,31};
            case 'B':return {30,17,17,30,17,17,30};
            case 'A':return {14,17,17,31,17,17,17};
            case 'L':return {16,16,16,16,16,16,31};
            case 'S':return {15,16,16,14,1,1,30};
            case 'E':return {31,16,16,30,16,16,31};
            case 'O':return {14,17,17,17,17,17,14};
            case 'C':return {15,16,16,16,16,16,15};
            case 'D':return {30,17,17,17,17,17,30};
            case 'V':return {17,17,17,17,17,10,4};
            default:return {};
        }
    }
    void title(){
        for(int y=0;y<H;++y)for(int x=0;x<197;++x){
            const double shadow=std::min({(x+2)/20.,(197-x)/28.,(y+6)/11.,(57-y)/14.,.92});
            auto& base=a[y*W+x];base=fade(base,0x051322,shadow);
        }
        int x=22;
        for(const char c:juce::String("ESOTERIC DEVICES").toStdString()){
            auto letter=glyph(c);
            for(int row=0;row<7;row++)for(int j=0;j<5;++j)
                if(letter[row]&(16>>j))px(x+j,7+row,0xb8ece0);
            x+=c==' '?6:8;
        }
        for(int i=0;i<3;++i)for(int y=0;y<7;++y)box(151+i*6-y/3,7+y,3,1,i==0?0x16ebb1:i==1?0x7eff98:0xff59b1);
        for(int layer=3;layer>=0;--layer){
            int left=15;
            for(const char c:juce::String(EI_ANIMAL?"ANIMALIST":"TRIBALIST").toStdString()){
                auto letter=glyph(c);
                const bool thin=c=='I';
                for(int row=0;row<7;++row)for(int j=thin?1:0;j<(thin?4:5);++j)if(letter[row]&(16>>j)){
                    for(int t=0;t<3;++t){
                        const int v=row*3+t;
                        const int dx=left+(j-(thin?1:0))*3+(20-v)/4;
                        C col=layer==3?0x081020:layer==2?0xb02a86:layer==1?0x005457:
                            v<10?fade(0xe4ffab,0x98ff9f,v/9.):fade(0x66f7a2,0x00d9bc,(v-10)/10.);
                        box(dx+layer,19+v+layer+(layer==3?2:0),4,1,col);
                    }
                }
                left+=thin?12:19;
            }
        }
    }
public:
    juce::Image image(){
        sunset();forest();undergrowth();frog();title();
        if(EI_ANIMAL){
            for(auto& col:a){
                const unsigned r=(col>>16)&255,g=(col>>8)&255,b=col&255;
                col=((r*9+b*1)/10<<16)|((g*7+b*3)/10<<8)|std::min(255u,b+g/4+9);
            }
        }
        juce::Image out(juce::Image::RGB,W,H,false);
        juce::Image::BitmapData map(out,juce::Image::BitmapData::writeOnly);
        for(int y=0;y<H;++y)for(int x=0;x<W;++x)
            map.setPixelColour(x,y,juce::Colour(0xff000000u|a[y*W+x]));
        return out;
    }
};
inline void draw(juce::Graphics& g,juce::Rectangle<float> r){
    static const juce::Image print=Print{}.image();
    juce::Graphics::ScopedSaveState saved(g);
    g.setImageResamplingQuality(juce::Graphics::lowResamplingQuality);
    g.drawImage(print,r,juce::RectanglePlacement::stretchToFit);
}
} // namespace studio::canopy

