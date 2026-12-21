#pragma once
#include <gdiplus.h>
#include <string>
#include <cmath>
#include <cstdlib>
#include <algorithm>
#include <cstdio>

using Text=std::string;
static Gdiplus::Graphics* g=nullptr;
static Text join(const Text& a,const Text& b){return a+b;}
static Text number(int i){return std::to_string(i);}
static Text two(int i){return (i<10?"0":"")+number(i);}
static Text decimal(int n,int d){return number(n/d)+"."+(d==10?number(n%10):number(n%1000/100)+two(n%100));}
static double sinNum(double n){return std::sin(n);}
static double cosNum(double n){return std::cos(n);}
static int absNum(int n){return std::abs(n);}
static Text waveName(int id){return names[id];}
static int sizeOf(int n){return lengths[n];}
static Gdiplus::Color rgb(const Text& hex){return Gdiplus::Color(0xff000000u|std::strtoul(hex.c_str()+1,nullptr,16));}
static void line(double x,double y,double x2,double y2,double w,const Text& color){
    Gdiplus::Pen pen(rgb(color),float(w));
    g->DrawLine(&pen,float(x),float(y),float(x2),float(y2));
}
static void disk(double x,double y,double r,const Text& a,const Text& b){
    using namespace Gdiplus;
    RectF rect(float(x-r),float(y-r),float(r*2),float(r*2));
    LinearGradientBrush brush(rect,rgb(a),rgb(b),LinearGradientModeVertical);
    g->FillEllipse(&brush,rect);
}
static void box(int x,int y,int w,int h,int r,const Text& a,const Text& b){
    using namespace Gdiplus;
    Rect rect(x,y,w,h);
    LinearGradientBrush brush(rect,rgb(a),rgb(b),LinearGradientModeVertical);
    if(!r){g->FillRectangle(&brush,rect);return;}
    GraphicsPath path;
    int d=r*2;
    path.AddArc(x,y,d,d,180,90);path.AddArc(x+w-d,y,d,d,270,90);
    path.AddArc(x+w-d,y+h-d,d,d,0,90);path.AddArc(x,y+h-d,d,d,90,90);
    path.CloseFigure();g->FillPath(&brush,&path);
}
static void label(int x,int y,const Text& str,int z,int f,const Text& col,int align){
    using namespace Gdiplus;
    WCHAR buf[256]={};
    MultiByteToWideChar(CP_UTF8,0,str.c_str(),-1,buf,256);
    Gdiplus::Font font(f==2?L"Consolas":f==3?L"Arial Black":L"Arial",float(z),f==3?FontStyleRegular:FontStyleBold,UnitPixel);
    SolidBrush brush(rgb(col));
    StringFormat fmt(StringFormat::GenericTypographic());
    fmt.SetAlignment(static_cast<StringAlignment>(align));fmt.SetLineAlignment(StringAlignmentCenter);
    g->DrawString(buf,-1,&font,PointF(float(x),float(y)),&fmt,&brush);
}
static void wave(int id,int l,int r){
    int n=lengths[id];double last=124;
    for(int i=0;i<520;i++){
        int j=n*i/520,end=std::max(j+1,n*(i+1)/520),a=255,b=0;
        for(;j<end;j++){
            int v=pcm[offsets[id]+j];a=std::min(v,a);b=std::max(v,b);
        }
        int x=i+440;
        double h=124-(b-128)*.28,d=124-(a-128)*.28;
        auto col=x>=l&&x<=r?"#befb91":"#607e60";
        line(x-1,last,x,h,1.35,col);if(d!=h)line(x,h,x,d,1,col);last=d;
    }
}

