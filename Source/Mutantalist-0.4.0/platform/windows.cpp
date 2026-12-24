#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <windowsx.h>
#include <objidl.h>
#include "../core/engine.h"
#include <commdlg.h>
#include <shellapi.h>
#include "graphics.h"
#include "panel.h"
#include "audio.h"

static Audio audio;
static Patch patch;
static int down=-1,focus=-1,dragX,dragY,initial;
static unsigned generation=0,display=0;
static uint64_t liveWord=0;
static bool localTrigger=false;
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
    patch.run=0;localTrigger=false;disconnect();publish(18);
    if(!probe)MessageBoxW(window,msg,L"Mutantalist",MB_OK|MB_ICONWARNING);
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

static Patch mySample;
static std::filesystem::path imported;
static std::vector<std::pair<unsigned,std::unique_ptr<Clip>>> retired;
static void selectStudy(int i,bool play=true){
    if(!isBank(patch)&&custom)mySample=patch;
    int page=patch.menu;
    disconnect();
    patch=example(bank,i);patch.menu=page;
    patch.run=play;localTrigger=false;display=0;
    publish(120);
}
static Slices original;
static void setClip(Clip next,Text title,const std::filesystem::path& path={}){
    auto ptr=std::make_unique<Clip>(std::move(next));
    Slices cuts=ptr->cues.count>1?ptr->cues:autoSlice(*ptr);
    disconnect();localTrigger=false;display=0;
    if(custom)retired.emplace_back(generation,std::move(custom));
    custom=std::move(ptr);fileTitle=title;imported=path;
    fullScope.data=smallScope.data=nullptr;
    patch=Patch{};patch.data=custom->pcm.data();patch.cuts=original=cuts;
    patch.menu=1;patch.subOn=0;patch.loop=0;
    mySample=patch;publish(120);
}
static std::wstring wideString(const std::string& str){
    std::wstring w(str.size()+1,L'\0');
    MultiByteToWideChar(CP_UTF8,0,str.c_str(),-1,w.data(),int(w.size()));return w;
}
static void fileError(const std::exception& e){
    if(!probe)MessageBoxW(window,wideString(e.what()).c_str(),L"Mutantalist",MB_OK|MB_ICONWARNING);
}
static void loadFile(const std::filesystem::path& path){
    try{
        auto name=path.stem().wstring();
        if(name.size()>23)name=name.substr(0,21)+L"..";
        setClip(openWave(path),std::filesystem::path(name).u8string(),path);
    }catch(const std::exception& e){fileError(e);}
}
static void chooseFile(bool save){
    wchar_t file[32768]{};
    if(save)swprintf_s(file,L"Mutantalist-cut-%02d.wav",patch.specimen+1);
    OPENFILENAMEW dialog{};dialog.lStructSize=sizeof(dialog);dialog.hwndOwner=window;
    dialog.lpstrFilter=L"Wave audio (*.wav)\0*.wav\0\0";dialog.lpstrFile=file;dialog.nMaxFile=32768;
    dialog.lpstrDefExt=L"wav";dialog.Flags=OFN_EXPLORER|OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST|(save?OFN_OVERWRITEPROMPT:OFN_FILEMUSTEXIST);
    if(save){
        if(!GetSaveFileNameW(&dialog))return;
        try{
            std::error_code ec;
            if(!imported.empty()&&std::filesystem::equivalent(imported,file,ec))throw std::runtime_error("Use a new name to preserve your original recording.");
            int n=patch.length(),a=beginCell(n,patch.head),b=endCell(n,a,patch.tail);
            saveCut(file,patch.data+patch.cuts.at[patch.specimen]+a,b-a);
        }catch(const std::exception& e){fileError(e);}
    }else if(GetOpenFileNameW(&dialog))loadFile(file);
}
static void resetCuts(Slices cuts,int id=0){
    disconnect();localTrigger=false;display=0;patch.run=0;
    patch.cuts=cuts;patch.specimen=std::clamp(id,0,cuts.count-1);patch.head=0;patch.tail=1000;
    publish(120);
}
static void isolate(){
    int start=patch.cuts.at[patch.specimen],n=patch.length();
    Clip clip;clip.pcm.assign(patch.data+start,patch.data+start+n);clip.cues.grid(1,n);
    setClip(std::move(clip),scenes[study(patch)].name);
}
static void selectPart(int i,bool audition){
    if(i<0||i>=patch.cuts.count)return;
    if(isBank(patch)){selectStudy(i,audition||patch.run);return;}
    patch.specimen=i;patch.head=0;patch.tail=1000;
    if(patch.source==0){
        ++generation;patch.run=audition||patch.run;display=0;publish(patch.run?17:-1);
    }else {publish(audition?17:-1);if(audition&&!patch.run)localTrigger=true;}
}
static void change(int id,int value){
    if(id==0){
        value=std::clamp(value,0,patch.cuts.count-1);
        if(value!=patch.specimen){
            // Turning a dial changes its target only. The Examples buttons
            // and function keys deliberately recall a complete sound.
            patch.specimen=value;publish();
        }
    }else{setVal(id,patch,value);publish();}
}
static int frameAt(int x){
    int n=patch.cuts.at[patch.cuts.count];return std::clamp(int((x-80)*double(n)/880),0,n-1);
}
static int nearMark(int x){
    int n=patch.cuts.at[patch.cuts.count];int found=-1;double distance=6.01;
    for(int j=1;j<patch.cuts.count;j++){
        double d=std::abs(80+880.*patch.cuts.at[j]/n-x);
        if(d<distance){found=j;distance=d;}
    }
    return found;
}
static void removeMark(int j){
    if(j<=0||j>=patch.cuts.count||isBank(patch))return;
    auto q=patch.cuts;q.erase(j);resetCuts(q,j-1);
}
static void editGrid(int id){
    if(id==228){chooseFile(true);return;}
    bool builtIn=isBank(patch);
    if(builtIn){
        if(id==226)return;
        isolate();
        if(id==220||id==227)return;
    }
    if(id==226){removeMark(patch.specimen?patch.specimen:1);return;}
    auto q=patch.cuts;
    if(id==220)q=autoSlice(*custom);
    else if(id==227)q=original;
    else if(id>=221&&id<=225)q.grid(id==221?1:2<<(id-221),custom->size());
    resetCuts(q);
}
static void press(int i){
    if(i>=180&&i<180+sceneCount){selectStudy(i-180);return;}
    if(i==229&&custom){
        if(!isBank(patch)){patch.menu=1;InvalidateRect(window,nullptr,FALSE);return;}
        disconnect();patch=mySample;patch.run=0;patch.menu=1;localTrigger=false;display=0;publish(120);return;
    }
    if(i==120){chooseFile(false);return;}
    if(i>=220&&i<=228){editGrid(i);return;}
    if(i==35){
        MessageBoxW(window,
          L"F1 to F12 recall studies with effects. Sample Select changes only the source. Pick a study, then choose Slicer and Cut study to work on its dry source. My Sample recalls the last loaded audio. A new import or Cut study replaces this working copy.\n\n"
          L"Drop a WAV or use Load WAV. Mono or stereo, PCM or float, up to 3 minutes. Markers in the file take priority. Auto detects hits. Number buttons make equal divisions.\n\n"
          L"Click a region to play. Double-click to split. Drag markers or use the wheel over one. Hold Shift to step a single frame. Right-click a marker to join. Save cut writes the trimmed source at 48 kHz, before FX.\n\n"
          L"Use the top display to drag Head or Tail. The Play knobs work by dragging or scrolling. Shift makes fine changes. Loop repeats. Space retriggers. Esc stops playback and clears the effects.\n\n"
          L"Use Voice for output level, Ring Mod and bass. Sub -1 follows short loops. B toggles bass, K plays a kick. Delay + Grain controls the stereo effects. Feedback repeats the delay. FX A and B have their own feedback. Each dial has an independent LFO.\n\n"
          L"Free uses no clock. Choose MIDI or Pulse and press Start to arm. MIDI receives transport and 24 PPQN. Pulse uses channel one of a line input.\n\n"
          L"Esoteric Devices by Cult of 23. Based on the Mutant adaptation of Ross Fish / M\u00f8ffenzeef M\u00f8dular MSG, CC BY-NC-SA. David Johnson-Davies (CC BY 4.0), Tim Barrass (Mozzi). Noncommercial edition.",
          L"MUTANTALIST   /   0.4.0",MB_OK|MB_ICONINFORMATION);return;
    }
    // A hand strike on an unarmed external source must still offer Stop.
    if(i==15 && localTrigger)i=18;
    int old=patch.source;choose(i,patch);
    if(i==19||(i>=130&&i<=136)){InvalidateRect(window,nullptr,FALSE);return;}
    if(i==18||patch.source!=old||(i==15&&!patch.run)){
        localTrigger=false;disconnect();publish(18);return;
    }
    if(i==17 && !(patch.source>=2 && patch.run)){
        localTrigger=patch.source>=2;
        ++generation;
    }
    if(i==15 && patch.run && patch.source==0)++generation;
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
        Text status=!audioOK?"AUDIO UNAVAILABLE":patch.run&&patch.source>=2?
            join((display&131072)?"SYNC  /  ":"WAIT  /  ",patch.source==2?"MIDI":"PULSE"):
            pos>=0?"PLAYING":patch.source==0?"FREE":"READY";
        Patch shown=patch;
        if(localTrigger)shown.run=1;
        Patch live=pos>=0 ? displayPatch(shown,liveWord) : shown;
        live.specimen=std::clamp(live.specimen,0,shown.cuts.count-1);
        if(pos>=0)pos=int(double(pos)*live.length()/65534);
        face(shown,pos,(display&65536)!=0,focus,down,status,int((display>>18)&1),live);
        g=nullptr;
    }
    if(snapshot){
        CLSID png={0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0x00,0x00,0xf8,0x1e,0xf3,0x2e}};
        auto file=std::wstring(L"build\\panel-")+std::to_wstring(patch.menu)+L".png";
        image.Save(file.c_str(),&png,nullptr);
    }else {Graphics dest(dc);dest.DrawImage(&image,0,0);}
}
static void updateReadout(HWND hwnd){
    unsigned ack=audio.ack.load(std::memory_order_acquire);
    retired.erase(std::remove_if(retired.begin(),retired.end(),[&](const auto& pair){return pair.first<=ack;}),retired.end());
    uint64_t frame=audio.readout.load(std::memory_order_relaxed);
    unsigned v=Audio::flags(frame);
    uint64_t word=frame>>20;
    // A one-shot may finish inside a single buffer. Ignore the completion of
    // an older strike if another trigger or Start has already been issued.
    unsigned done=audio.finished.exchange(0);
    if(done && done==generation && (patch.source==0 || localTrigger)){
        patch.run=0;localTrigger=false;
        InvalidateRect(hwnd,nullptr,FALSE);
    }
    if(display!=v || liveWord!=word){
        display=v;liveWord=word;InvalidateRect(hwnd,nullptr,FALSE);
    }
}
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
        updateReadout(hwnd);
        if(audio.inputError.exchange(false))fail(L"Cannot capture stereo at 48 kHz on that input. Choose another device or MIDI.");
        if(audio.failed.exchange(false)){audioOK=false;fail(L"Audio output stopped. Restart the application to reconnect.");}
        return 0;}
    case WM_DROPFILES:{
        HDROP drop=reinterpret_cast<HDROP>(wp);wchar_t path[32768]{};
        if(DragQueryFileW(drop,0,path,32768))loadFile(path);
        DragFinish(drop);return 0;}
    case WM_RBUTTONDOWN:
        if(hit(x,y,patch)==211)removeMark(nearMark(x));
        return 0;
    case WM_KEYDOWN:
        if(lp&(1u<<30))return 0;
        if(wp==VK_SPACE)press(17);
        if(wp=='L')press(16);
        if(wp=='I')press(35);
        if(wp=='M')press(19);
        if(wp=='K')press(33);
        if(wp==VK_ESCAPE)press(18);
        if(wp=='B')press(6);
        if(wp=='F')press(7);
        if(wp=='P')press(8);
        if(wp=='R')press(23);
        if(wp>='1'&&wp<='9')selectPart(int(wp-'1'),true);
        if(wp>=VK_F1&&wp<=VK_F12)selectStudy(int(wp-VK_F1));
        if(wp=='O'&&(GetKeyState(VK_CONTROL)&0x8000))chooseFile(false);
        return 0;
    case WM_LBUTTONDBLCLK:
    case WM_LBUTTONDOWN:{
        down=hit(x,y,patch);
        if(down<0)return 0;
        if(down==211){
            int pos=frameAt(x);
            if(isBank(patch)){selectPart(patch.cuts.find(pos),true);down=-1;return 0;}
            marker=nearMark(x);
            if(msg==WM_LBUTTONDBLCLK && marker<0){
                Slices q=patch.cuts;
                int k=q.add(snap(*custom,pos,48));
                if(k>0)resetCuts(q,k);
                else if(q.count==MAXCUT&&!probe)MessageBoxW(hwnd,L"Join two parts before adding another marker.",L"32 slices",MB_OK);
                down=-1;return 0;
            }
            if(marker<0){selectPart(patch.cuts.find(pos),true);down=-1;return 0;}
            SetCapture(hwnd);dragX=x;initial=patch.cuts.at[marker];return 0;
        }
        if(down==210){
            int n=patch.length(),a=beginCell(n,patch.head),b=endCell(n,a,patch.tail);
            int k=int((x-440)*double(n)/520);
            focus=std::abs(k-a)<std::abs(k-b)?2:3;
            dragX=x;initial=getVal(focus,patch);SetCapture(hwnd);return 0;
        }
        if(msg==WM_LBUTTONDBLCLK&&knob(down)){
            int val=down==4&&patch.lockOn?4:down==13&&patch.source==3?20:down==14&&patch.source==3?0:getVal(down,Patch{});
            if(down==3)val=1000;
            change(down,val);down=-1;return 0;
        }
        SetCapture(hwnd);
        if(knob(down)){
            focus=down;dragX=x;dragY=y;initial=getVal(down,patch);
            if(isSlider(down))setVal(down,patch,sliderAt(down,x,patch));
            else{
                int step=clickDelta(down,x,patch);
                if(step){setVal(down,patch,initial+step);initial=getVal(down,patch);}
            }
            publish();
        }else press(down);
        return 0;}
    case WM_MOUSEMOVE:{
        int ctl=hit(x,y,patch);
        SetCursor(LoadCursorW(nullptr,knob(ctl)?(isSlider(ctl)?IDC_SIZEWE:IDC_SIZENS):ctl>=0?IDC_HAND:IDC_ARROW));
        if(down==211&&marker>0&&!isBank(patch)){
            if(std::abs(x-dragX)>0){
                int k=(wp&MK_SHIFT)?initial+x-dragX:frameAt(x);
                patch.cuts.move(marker,(wp&MK_SHIFT)?k:snap(*custom,k,60));publish();
            }
            return 0;
        }
        if(down==210&&(focus==2||focus==3)){
            int n=patch.length(),a=beginCell(n,patch.head);
            double distance=(x-dragX)*(wp&MK_SHIFT?.1:1.)*1000./520;
            if(focus==3)distance*=double(n)/std::max(1,n-a-10);
            change(focus,initial+int(std::round(distance)));return 0;
        }
        if(knob(down)){
            int next=isSlider(down)?sliderAt(down,x,patch):dragVal(down,initial,dragY-y+(x-dragX)*.35,(wp&MK_SHIFT)!=0,patch);
            change(down,next);
        }
        return 0;}
    case WM_LBUTTONUP:ReleaseCapture();return 0;
    case WM_CAPTURECHANGED:marker=down=focus=-1;InvalidateRect(hwnd,nullptr,FALSE);return 0;
    case WM_MOUSEWHEEL:{
        POINT pt{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};ScreenToClient(hwnd,&pt);
        int i=hit(int((pt.x-ox)/scale),int((pt.y-oy)/scale),patch);
        if(i==211&&!isBank(patch)){
            int j=nearMark(int((pt.x-ox)/scale));
            if(j>0){patch.cuts.move(j,patch.cuts.at[j]+(GET_WHEEL_DELTA_WPARAM(wp)>0?1:-1)*((wp&MK_SHIFT)?1:48));publish();}
        }
        if(knob(i)){
            int delta=GET_WHEEL_DELTA_WPARAM(wp)>0?1:-1;
            if((i==1||i==2||i==3||(i>=100&&i<=103))&&!(wp&MK_SHIFT))delta*=10;
            change(i,getVal(i,patch)+delta);
        }
        return 0;}
    case WM_DESTROY:KillTimer(hwnd,1);PostQuitMessage(0);return 0;
    }
    return DefWindowProcW(hwnd,msg,wp,lp);
}
static int smoke(){
    if(!audioOK)return 2;
    for(int j=0;j<=6;j++){press(130+j);if(patch.menu!=j)return 3;paint(nullptr,1040,764,true);}
    for(int j=0;j<sceneCount;j++){
        audio.audible=0;press(180+j);Sleep(95);updateReadout(window);
        if(!patch.run||study(patch)!=j||!audio.audible||!(display&65535))return 40+j;
    }
    press(18);Sleep(110);if(audio.indicators()!=0)return 5;
    press(131);press(227);
    if(isBank(patch)||patch.cuts.count<3)return 6;
    paint(nullptr,1040,764,true);press(223);
    if(patch.cuts.count!=8)return 7;
    press(226);if(patch.cuts.count!=7)return 8;
    press(220);if(patch.cuts.count<2)return 9;
    press(180);press(229);if(isBank(patch)||patch.run)return 10;
    loadFile(L"build\\import-16.wav");
    if(!custom||patch.cuts.count<2)return 11;
    press(223);selectPart(2,true);
    // Allow time for the OS audio buffers. The public test WAV is one second long.
    for(int tries=0;tries<200&&patch.run;++tries){Sleep(5);updateReadout(window);}
    if(patch.loop||patch.run||patch.specimen!=2)return 12;
    press(16);press(15);Sleep(145);updateReadout(window);
    if(!patch.run||!audio.audible||!(display&65535))return 13;
    for(int i=0;i<4;i++)press(61+9*i);
    Sleep(180);updateReadout(window);
    if(!(display&65535)||liveWord==packPositions(patch))return 14;
    press(18);Sleep(125);if(audio.indicators()||patch.run)return 15;
    press(11);press(17);Sleep(110);updateReadout(window);
    if(!localTrigger||patch.run||!(display&65535))return 16;
    press(15);Sleep(110);if(localTrigger||audio.indicators()!=0)return 17;
    press(9);press(33);Sleep(74);if(!(audio.indicators()&262144))return 18;
    press(18);Sleep(95);if(audio.indicators()!=0)return 19;
    auto reel=std::filesystem::path(L"data\\material.wav");
    if(std::filesystem::exists(reel)){
        loadFile(reel);
        if(patch.cuts.count!=sceneCount)return 20;
        for(int i=0;i<sceneCount;i++)if(patch.cuts.at[i]!=i*8*SR)return 21;
    }
    return 0;
}
int WINAPI wWinMain(HINSTANCE h,HINSTANCE,PWSTR args,int show){
    probe=wcscmp(args,L"--probe")==0;audio.testing=probe;
    auto res=FindResourceW(h,MAKEINTRESOURCEW(2),RT_RCDATA);
    if(!res)return 31;
    try{bank=loadWave(static_cast<const uint8_t*>(LockResource(LoadResource(h,res))),SizeofResource(h,res));}catch(...){return 32;}
    if(bank.cues.count!=sceneCount)return 33;
    patch=example(bank,0);
    if(!probe){
        LARGE_INTEGER now{};
        QueryPerformanceCounter(&now);
        audio.s.eventSeed=1+int(now.QuadPart%2000000000);
    }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    Gdiplus::GdiplusStartupInput gi;ULONG_PTR token;
    if(Gdiplus::GdiplusStartup(&token,&gi,nullptr)!=Gdiplus::Ok)return 1;
    WNDCLASSEXW wc{};wc.cbSize=sizeof wc;wc.hInstance=h;wc.style=CS_DBLCLKS|CS_HREDRAW|CS_VREDRAW;
    wc.lpfnWndProc=handle;wc.lpszClassName=L"EI_Mutantalist";wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    wc.hIcon=LoadIconW(h,MAKEINTRESOURCEW(1));RegisterClassExW(&wc);
    RECT work{};SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0);
    float ratio=std::min({(work.right-work.left-60)/1040.f,(work.bottom-work.top-96)/764.f,GetDpiForSystem()/96.f});
    RECT rect{0,0,LONG(1040*ratio),LONG(764*ratio)};
    AdjustWindowRect(&rect,WS_OVERLAPPEDWINDOW,FALSE);
    window=CreateWindowExW(0,wc.lpszClassName,L"MUTANTALIST   /   Esoteric Devices by Cult of 23   /   0.4.0",WS_OVERLAPPEDWINDOW,CW_USEDEFAULT,CW_USEDEFAULT,
        rect.right-rect.left,rect.bottom-rect.top,nullptr,nullptr,h,nullptr);
    if(!window)return 1;
    DragAcceptFiles(window,TRUE);
    audioOK=audio.start();publish();
    int result=0;
    if(probe){result=smoke();DestroyWindow(window);}
    else{
        ShowWindow(window,show);SetTimer(window,1,33,nullptr);
        if(!audioOK)fail(L"Cannot open the default Windows output at 48 kHz. Check your audio device and restart.");
        MSG m;while(GetMessageW(&m,nullptr,0,0)>0){TranslateMessage(&m);DispatchMessageW(&m);}
    }
    disconnect();audio.stop();Gdiplus::GdiplusShutdown(token);return result;
}
