#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <windowsx.h>
#include <objidl.h>
#include "../core/engine.h"
#include "../build/data.h"
#include "graphics.h"
#include "panel.h"
#include "audio.h"

static Audio audio;
static Patch patch;
static int down=-1,focus=-1,dragX,dragY,initial;
static unsigned generation=0,display=0;
static HMIDIIN midiDevice=nullptr;
static int midiId=0,pulseId=0;
static bool audioOK=false,probe=false;
static float scale=1,ox=0,oy=0;
static HWND window=nullptr;
static void publish(int action=-1){
    audio.commands.push({patch,action,generation});
    InvalidateRect(window,nullptr,FALSE);
}
static void CALLBACK midiReceived(HMIDIIN,UINT kind,DWORD_PTR token,DWORD_PTR data,DWORD_PTR){
    if(kind==MIM_DATA||kind==MIM_MOREDATA){
        int msg=int(data&255);
        if(msg==248||msg==250||msg==251||msg==252||msg==242||msg==255)audio.events.push({msg,unsigned(token)});
    }
}
static void disconnect(){
    generation++;
    if(midiDevice){midiInStop(midiDevice);midiInReset(midiDevice);midiInClose(midiDevice);midiDevice=nullptr;}
    audio.closeCapture();
}
static void fail(const wchar_t* msg){
    patch.run=0;disconnect();publish(18);
    if(!probe)MessageBoxW(window,msg,L"Mutant",MB_OK|MB_ICONWARNING);
}
static bool pickDevice(bool isMidi){
    int& selected=isMidi?midiId:pulseId;
    unsigned n=isMidi?midiInGetNumDevs():waveInGetNumDevs();
    if(!n){fail(isMidi?L"No MIDI input. Connect a MIDI device and arm again.":L"No audio input found. Connect a line input and arm again.");return false;}
    if(n==1){selected=0;return true;}
    HMENU menu=CreatePopupMenu();
    for(unsigned i=0;i<n;i++){
        MIDIINCAPSW m{};WAVEINCAPSW w{};
        if(isMidi)midiInGetDevCapsW(i,&m,sizeof m);else waveInGetDevCapsW(i,&w,sizeof w);
        AppendMenuW(menu,MF_STRING|(i==unsigned(selected)?MF_CHECKED:0),i+1,isMidi?m.szPname:w.szPname);
    }
    POINT pt;GetCursorPos(&pt);
    int choice=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_NONOTIFY,pt.x,pt.y,0,window,nullptr);
    DestroyMenu(menu);
    if(!choice)return false;
    selected=choice-1;return true;
}
static void press(int i){
    if(i==19){
        MessageBoxW(window,
          L"Space or Bang restarts the slice. L toggles looping. Esc stops and disarms.\n\n"
          L"Head sets the start. Tail sets the length in the remaining sound. Drag vertically, use the wheel or double-click to reset. Shift changes the sensitivity.\n\n"
          L"WT AM 01–23 are from MSG. Press 1–9 for the nine new waves. B adds a sub one octave below the selected loop. F and P switch the flanger or phaser on and off. Drag the sliders horizontally. Sweep sets seconds per cycle.\n\n"
          L"R locks AM to the loop. Turn AM Ratio for subdivisions or multiples. Speed runs from silent pause to 1.500x. Shift + wheel trims by 0.001x. Double-click Speed for 1x.\n\n"
          L"INT retriggers at the chosen rate. MIDI takes 24 PPQN plus transport. Pulse takes rising edges on input 1. Use a suitable audio interface at line level. Select a clock and press Start or Arm. If several inputs exist, choose one from the menu.\n\n"
          L"Local CC BY-NC-SA adaptation of Ross Fish / Møffenzeef Mødular's MSG at github.com/moffenzeefmodular. Credits include David Johnson-Davies (CC BY 4.0) and Tim Barrass (Mozzi). Adapted engine, clock and UI by Esoteric Instruments.",
          L"MUTANT   /   WT AM   0.1.1",MB_OK|MB_ICONINFORMATION);return;
    }
    int old=patch.source;choose(i,patch);
    if(i==18||patch.source!=old||(i==15&&!patch.run)){disconnect();publish(18);return;}
    if(i==15&&patch.run&&patch.source>=2){
        if(!pickDevice(patch.source==2)){patch.run=0;publish(18);return;}
        generation++;
        if(patch.source==2){
            if(midiInOpen(&midiDevice,midiId,(DWORD_PTR)&midiReceived,generation,CALLBACK_FUNCTION)||midiInStart(midiDevice)){
                fail(L"The selected MIDI input could not be opened. Check whether it is in use.");return;
            }
        }else if(!audio.capture(pulseId,generation)){
            fail(L"Cannot capture stereo at 48 kHz on that input. Choose another device or MIDI.");return;
        }
    }
    publish(i);
}
static void paint(HDC dc,int w,int h,bool snapshot){
    using namespace Gdiplus;
    if(w<1||h<1)return;
    Bitmap image(w,h,PixelFormat32bppPARGB);
    {
        Graphics ctx(&image);g=&ctx;
        ctx.Clear(Color(0xff191b18));
        ctx.SetSmoothingMode(SmoothingModeAntiAlias);
        ctx.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
        scale=std::min(w/1040.f,h/764.f);
        ox=(w-1040*scale)/2;oy=(h-764*scale)/2;
        ctx.TranslateTransform(ox,oy);ctx.ScaleTransform(scale,scale);
        int pos=int(display&65535)-1;
        Text status=!audioOK?"AUDIO UNAVAILABLE":patch.run?(patch.source==1?"INTERNAL":join((display&131072)?"SYNC  /  ":"WAIT  /  ",patch.source==2?"MIDI":"PULSE")):pos>=0?"PLAYING":"PRESS BANG TO PLAY";
        face(patch,pos,(display&65536)!=0,focus,down,status);g=nullptr;
    }
    if(snapshot){
        CLSID png={0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0x00,0x00,0xf8,0x1e,0xf3,0x2e}};
        image.Save(L"build\\native.png",&png,nullptr);
    }else {Graphics dest(dc);dest.DrawImage(&image,0,0);}
}
static bool knob(int i){return (i>=0&&i<6)||i==13||i==14||(i>=20&&i<=22);}
static LRESULT CALLBACK handle(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp){
    int x=int((GET_X_LPARAM(lp)-ox)/scale),y=int((GET_Y_LPARAM(lp)-oy)/scale);
    switch(msg){
    case WM_GETMINMAXINFO:{
        auto* m=reinterpret_cast<MINMAXINFO*>(lp);m->ptMinTrackSize={670,465};return 0;}
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:{
        PAINTSTRUCT ps;HDC dc=BeginPaint(hwnd,&ps);RECT r;GetClientRect(hwnd,&r);
        paint(dc,r.right,r.bottom,false);EndPaint(hwnd,&ps);return 0;}
    case WM_TIMER:{
        unsigned v=audio.display.load();
        if(display!=v){display=v;InvalidateRect(hwnd,nullptr,FALSE);}
        if(audio.inputError.exchange(false))fail(L"Cannot capture stereo at 48 kHz on that input. Choose another device or MIDI.");
        if(audio.failed.exchange(false)){audioOK=false;fail(L"Audio output stopped. Restart the application to reconnect.");}
        return 0;}
    case WM_KEYDOWN:
        if(lp&(1u<<30))return 0;
        if(wp==VK_SPACE)press(17);
        if(wp=='L')press(16);
        if(wp=='I')press(19);
        if(wp==VK_ESCAPE)press(18);
        if(wp=='B')press(6);
        if(wp=='F')press(7);
        if(wp=='P')press(8);
        if(wp=='R')press(23);
        if(wp>='1'&&wp<='9')press(24+int(wp-'1'));
        return 0;
    case WM_LBUTTONDBLCLK:
    case WM_LBUTTONDOWN:{
        down=hit(x,y,patch);
        if(down<0)return 0;
        if(msg==WM_LBUTTONDBLCLK&&knob(down)){
            int val=down==4&&patch.lockOn?4:down==13&&patch.source==3?20:down==14&&patch.source==3?0:getVal(down,Patch{});
            setVal(down,patch,val);down=-1;publish();return 0;
        }
        SetCapture(hwnd);
        if(knob(down)){
            focus=down;dragX=x;dragY=y;initial=getVal(down,patch);
            if(down>=20)setVal(down,patch,slideVal(down,x,patch));
            else if(down>=13){
                int dx=x-(down==13?131:291);
                if(absNum(dx)>40){initial+=dx>0?1:-1;setVal(down,patch,initial);}
            }
            publish();
        }else press(down);
        return 0;}
    case WM_MOUSEMOVE:{
        int ctl=hit(x,y,patch);
        SetCursor(LoadCursorW(nullptr,knob(ctl)?(ctl>=20?IDC_SIZEWE:IDC_SIZENS):ctl>=0?IDC_HAND:IDC_ARROW));
        if(knob(down)){
            int next=down>=20?slideVal(down,x,patch):dragVal(down,initial,dragY-y+(x-dragX)*.35,(wp&MK_SHIFT)!=0,patch);
            setVal(down,patch,next);publish();
        }
        return 0;}
    case WM_LBUTTONUP:ReleaseCapture();return 0;
    case WM_CAPTURECHANGED:down=focus=-1;InvalidateRect(hwnd,nullptr,FALSE);return 0;
    case WM_MOUSEWHEEL:{
        POINT pt{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};ScreenToClient(hwnd,&pt);
        int i=hit(int((pt.x-ox)/scale),int((pt.y-oy)/scale),patch);
        if(knob(i)){
            int delta=GET_WHEEL_DELTA_WPARAM(wp)>0?1:-1;
            if((i==1||i==2||i==3)&&!(wp&MK_SHIFT))delta*=10;
            setVal(i,patch,getVal(i,patch)+delta);publish();
        }
        return 0;}
    case WM_DESTROY:KillTimer(hwnd,1);PostQuitMessage(0);return 0;
    }
    return DefWindowProcW(hwnd,msg,wp,lp);
}
static int smoke(){
    paint(nullptr,1040,764,true);
    if(!audioOK)return 2;
    press(17);Sleep(180);
    if(!audio.audible||!audio.outputBlocks||!(audio.display&65535))return 3;
    press(18);Sleep(120);
    if(audio.display!=0)return 4;
    press(24);press(6);press(7);press(23);press(10);press(15);Sleep(220);
    if(!(audio.display&65535))return 5;
    press(18);Sleep(100);
    return audio.display==0?0:6;
}
int WINAPI wWinMain(HINSTANCE h,HINSTANCE,PWSTR args,int show){
    probe=wcscmp(args,L"--probe")==0;audio.testing=probe;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    Gdiplus::GdiplusStartupInput gi;ULONG_PTR token;
    if(Gdiplus::GdiplusStartup(&token,&gi,nullptr)!=Gdiplus::Ok)return 1;
    WNDCLASSEXW wc{};wc.cbSize=sizeof wc;wc.hInstance=h;wc.style=CS_DBLCLKS|CS_HREDRAW|CS_VREDRAW;
    wc.lpfnWndProc=handle;wc.lpszClassName=L"EI_Mutant";wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    wc.hIcon=LoadIconW(h,MAKEINTRESOURCEW(1));RegisterClassExW(&wc);
    RECT work{};SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0);
    float ratio=std::min({(work.right-work.left-60)/1040.f,(work.bottom-work.top-96)/764.f,GetDpiForSystem()/96.f});
    RECT rect{0,0,LONG(1040*ratio),LONG(764*ratio)};
    AdjustWindowRect(&rect,WS_OVERLAPPEDWINDOW,FALSE);
    window=CreateWindowExW(0,wc.lpszClassName,L"MUTANT   /   WT AM   0.1.1",WS_OVERLAPPEDWINDOW,CW_USEDEFAULT,CW_USEDEFAULT,
        rect.right-rect.left,rect.bottom-rect.top,nullptr,nullptr,h,nullptr);
    if(!window)return 1;
    audioOK=audio.start();
    int result=0;
    if(probe){result=smoke();DestroyWindow(window);}
    else{
        ShowWindow(window,show);SetTimer(window,1,33,nullptr);
        if(!audioOK)fail(L"Cannot open the default Windows output at 48 kHz. Check your audio device and restart.");
        MSG m;while(GetMessageW(&m,nullptr,0,0)>0){TranslateMessage(&m);DispatchMessageW(&m);}
    }
    disconnect();audio.stop();Gdiplus::GdiplusShutdown(token);return result;
}

