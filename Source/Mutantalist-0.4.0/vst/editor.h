#pragma once

// A child HWND per view. No process-wide DPI changes or host message loop.
class Editor final : public IPlugView {
    std::atomic<uint32> refs{1};
    Instrument& owner;
    Device& ui;
    Patch& patch;
    HWND window=nullptr;
    IPlugFrame* frame=nullptr;
    ULONG_PTR token=0;
    ViewRect size{0,0,1040,764};
    float scale=1,ox=0,oy=0;
    int gesture=-1;
    unsigned redraw=0;
    uint64_t display=0;

    void repaint(){if(window)InvalidateRect(window,nullptr,FALSE);}
    void begin(int id){
        if(id>=0 && id<4 && owner.handler){
            gesture=id;
            owner.handler->beginEdit(id);
        }
    }
    void end(){
        int id=gesture;
        gesture=-1;
        if(id>=0 && owner.handler)owner.handler->endEdit(id);
    }
    std::filesystem::path imported;
    void error(const std::exception& e){
        MessageBoxA(window,e.what(),"Mutantalist",MB_OK|MB_ICONWARNING);
    }
    void publish(int action,bool dragging=false){
        if(action==Paint){repaint();return;}
        if(action==Open||action==Save){chooseFile(action==Save);return;}
        if(action==Help){
            MessageBoxW(window,
             L"Play any note to trigger the selected region. On MIDI channel 10, notes 36 through 67 select individual regions. Release the last note to stop. Use Start in Free mode to latch a loop.\n\n"
             L"Examples recall whole sounds. Sample Select changes only the material. To edit a study, choose Slicer and Cut Study. Load WAV accepts mono or stereo WAV up to three minutes. The project saves the working audio and its cuts.\n\n"
             L"Click a region to play it. Double-click to split. Drag markers, scroll to nudge, Shift for one frame, right-click to join. Trim in the upper display. Save Cut writes the dry source.\n\n"
             L"Drag the four dials or use the wheel. Hold Shift to fine-tune. Double-click to reset. All four dials accept host automation. Each LFO has a dedicated destination.\n\n"
             L"Choose MIDI and Start for the host clock, or Pulse and Start for channel one of the optional Pulse input. The DAW must route this input.\n\n"
             L"Esoteric Devices by Cult of 23. Based on MUTANT and Ross Fish / M\u00f8ffenzeef M\u00f8dular (CC BY-NC-SA).",
             L"Mutantalist 0.4.0  /  VST3",MB_OK|MB_ICONINFORMATION);return;
        }
        if(action==Full){MessageBoxW(window,L"Join two parts before adding a new marker.",L"32 slices",MB_OK);return;}
        auto& b=owner.bridge;
        for(int i=0;i<4;i++){
            int n=getVal(i,patch);
            if(b.knobs[i].exchange(n)!=n&&owner.handler){
                if(gesture!=i){end();begin(i);}
                owner.handler->performEdit(i,normalized(i,n));
            }
        }
        if(!dragging)end();
        b.send(patch,action,ui.custom);
        if(action!=Play&&action!=Stop&&action!=Kick)owner.markChanged();
        ++owner.redraw;repaint();
    }
    void loadFile(const std::filesystem::path& path){
        try{
            auto name=path.stem().wstring();
            if(name.size()>23)name=name.substr(0,21)+L"..";
            int a=ui.install(openWave(path),std::filesystem::path(name).u8string());
            imported=path;publish(a);
        }catch(const std::exception& e){error(e);}
    }
    void chooseFile(bool save){
        wchar_t file[32768]{};
        if(save)swprintf_s(file,L"Mutantalist-cut-%02d.wav",patch.specimen+1);
        OPENFILENAMEW dialog{};dialog.lStructSize=sizeof(dialog);dialog.hwndOwner=window;
        dialog.lpstrFilter=L"Wave audio (*.wav)\0*.wav\0\0";dialog.lpstrFile=file;dialog.nMaxFile=32768;
        dialog.lpstrDefExt=L"wav";dialog.Flags=OFN_EXPLORER|OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST|(save?OFN_OVERWRITEPROMPT:OFN_FILEMUSTEXIST);
        if(save){
            if(!GetSaveFileNameW(&dialog))return;
            try{
                std::error_code ec;
                if(!imported.empty()&&std::filesystem::equivalent(imported,file,ec))throw std::runtime_error("Choose a new name to preserve the input file.");
                int n=0;const Frame* data=ui.cut(n);saveCut(file,data,n);
            }catch(const std::exception& e){error(e);}
        }else if(GetOpenFileNameW(&dialog))loadFile(file);
    }
    void press(int id){
        owner.bridge.readKnobs(patch);publish(ui.press(id));
    }
    void dimensions(){
        if(!window)return;
        RECT rc{};GetClientRect(window,&rc);
        scale=std::max(0.01f,std::min(rc.right/1040.f,rc.bottom/764.f));
        ox=(rc.right-1040*scale)/2;oy=(rc.bottom-764*scale)/2;
    }
    void draw(HDC dc){
        using namespace Gdiplus;
        RECT rc{};GetClientRect(window,&rc);
        if(rc.right<1 || rc.bottom<1)return;
        Bitmap image(rc.right,rc.bottom,PixelFormat32bppPARGB);
        {
            Graphics ctx(&image);
            ctx.Clear(Color(0xff191b18));
            ctx.SetSmoothingMode(SmoothingModeAntiAlias);
            ctx.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
            ctx.TranslateTransform(ox,oy);ctx.ScaleTransform(scale,scale);
            owner.bridge.readKnobs(patch);
            // The graphics binding is local to the editor thread.
            struct Bind {
                Graphics* previous=g;
                explicit Bind(Graphics* value){g=value;}
                ~Bind(){g=previous;}
            } bind(&ctx);
            ui.draw(display,"HOST");
        }
        Graphics target(dc);
        target.DrawImage(&image,0,0);
    }
    void tick(){
        auto& b=owner.bridge;
        b.collect();
        auto ack=b.done.load(std::memory_order_acquire);
        uint64_t current=ack==b.serial?b.frame.load(std::memory_order_relaxed):0;
        Patch previous=patch;
        b.readKnobs(patch);
        if(ack==b.serial)ui.finished(current);
        if(current!=display||changedPosition(patch,previous)||redraw!=owner.redraw||previous.run!=patch.run){
            display=current;redraw=owner.redraw;repaint();
        }
    }
    bool wheel(int x,int y,int direction,bool fine){
        owner.bridge.readKnobs(patch);
        int a=ui.wheel(x,y,direction>0?1:-1,fine);
        if(a==Paint)return false;
        publish(a);return true;
    }
    LRESULT handle(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp){
        int x=int((GET_X_LPARAM(lp)-ox)/scale),y=int((GET_Y_LPARAM(lp)-oy)/scale);
        switch(msg){
        case WM_SIZE:dimensions();repaint();return 0;
        case WM_ERASEBKGND:return 1;
        case WM_PAINT:{
            PAINTSTRUCT ps;
            HDC dc=BeginPaint(hwnd,&ps);
            try{draw(dc);}catch(...){}
            EndPaint(hwnd,&ps);return 0;
        }
        case WM_TIMER:tick();return 0;
        case WM_KEYDOWN:
            if(lp&(1u<<30))break;
            if(wp>=VK_F1&&wp<=VK_F12){press(180+int(wp-VK_F1));return 0;}
            if(wp=='O'&&(GetKeyState(VK_CONTROL)&0x8000)){press(120);return 0;}
            if(onKeyDown(char16(wp),0,0)==kResultTrue)return 0;
            break;
        case WM_DROPFILES:{
            auto drop=reinterpret_cast<HDROP>(wp);
            wchar_t path[32768]{};
            if(DragQueryFileW(drop,0,path,32768))loadFile(path);
            DragFinish(drop);return 0;
        }
        case WM_LBUTTONDBLCLK:
        case WM_LBUTTONDOWN:
        case WM_RBUTTONDOWN:{
            owner.bridge.readKnobs(patch);
            int a=ui.begin(x,y,msg==WM_LBUTTONDBLCLK,msg==WM_RBUTTONDOWN);
            bool track=a>=Paint&&msg!=WM_RBUTTONDOWN;
            if(track)SetCapture(hwnd);else ui.up();
            publish(a,track);return 0;
        }
        case WM_MOUSEMOVE:{
            int id=ui.hit(x,y,patch);
            auto cursor=id==210||(id==211&&!ui.isBank(patch)&&ui.nearCut(x)>0)||ui.isSlider(id)?IDC_SIZEWE:
                    ui.knob(id)?IDC_SIZENS:id>=0?IDC_HAND:IDC_ARROW;
            SetCursor(LoadCursorW(nullptr,cursor));
            if(GetCapture()==hwnd){owner.bridge.readKnobs(patch);publish(ui.drag(x,y,(wp&MK_SHIFT)!=0),true);}
            return 0;
        }
        case WM_MOUSEWHEEL:{
            POINT pt{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};ScreenToClient(hwnd,&pt);
            if(wheel(int((pt.x-ox)/scale),int((pt.y-oy)/scale),GET_WHEEL_DELTA_WPARAM(wp),(wp&MK_SHIFT)!=0))return 0;
            break;
        }
        case WM_LBUTTONUP:
            if(GetCapture()==hwnd)ReleaseCapture();
            end();ui.up();repaint();return 0;
        case WM_CAPTURECHANGED:end();ui.up();repaint();return 0;
        case WM_DESTROY:KillTimer(hwnd,1);end();return 0;
        case WM_NCDESTROY:SetWindowLongPtrW(hwnd,GWLP_USERDATA,0);window=nullptr;break;
        }
        return DefWindowProcW(hwnd,msg,wp,lp);
    }
    static LRESULT CALLBACK dispatch(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp){
        auto* self=reinterpret_cast<Editor*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
        if(msg==WM_NCCREATE){
            self=static_cast<Editor*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
            SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(self));
            self->window=hwnd;
        }
        if(self){try{return self->handle(hwnd,msg,wp,lp);}catch(...){return 0;}}
        return DefWindowProcW(hwnd,msg,wp,lp);
    }
public:
    explicit Editor(Instrument& instance):owner(instance),ui(instance.device),patch(instance.panel){owner.addRef();}
    ~Editor(){removed();setFrame(nullptr);owner.release();}
    tresult PLUGIN_API queryInterface(const TUID id,void** out) override {
        if(!out)return kInvalidArgument;
        *out=nullptr;
        if(!equalId(id,FUnknown_iid) && !equalId(id,IPlugView_iid))return kNoInterface;
        *out=static_cast<IPlugView*>(this);addRef();return kResultOk;
    }
    uint32 PLUGIN_API addRef() override {return ++refs;}
    uint32 PLUGIN_API release() override {auto n=--refs;if(!n)delete this;return n;}
    tresult PLUGIN_API isPlatformTypeSupported(FIDString type) override {
        return type && !std::strcmp(type,kPlatformTypeHWND) ? kResultTrue : kResultFalse;
    }
    tresult PLUGIN_API attached(void* parent,FIDString type) override {
        if(window || !parent || isPlatformTypeSupported(type)!=kResultTrue)return kResultFalse;
        WNDCLASSEXW wc{};wc.cbSize=sizeof wc;wc.hInstance=module;wc.lpfnWndProc=dispatch;
        wc.style=CS_DBLCLKS|CS_HREDRAW|CS_VREDRAW;wc.lpszClassName=editorClass;
        wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
        if(!RegisterClassExW(&wc) && GetLastError()!=ERROR_CLASS_ALREADY_EXISTS)return kResultFalse;
        Gdiplus::GdiplusStartupInput input;
        if(!token && Gdiplus::GdiplusStartup(&token,&input,nullptr)!=Gdiplus::Ok)return kResultFalse;
        auto created=CreateWindowExW(0,editorClass,L"Mutantalist",WS_CHILD|WS_VISIBLE|WS_CLIPSIBLINGS,
            0,0,size.getWidth(),size.getHeight(),static_cast<HWND>(parent),nullptr,module,this);
        if(!created){removed();return kResultFalse;}
        DragAcceptFiles(window,TRUE);dimensions();SetTimer(window,1,33,nullptr);tick();return kResultTrue;
    }
    tresult PLUGIN_API removed() override {
        if(window)DestroyWindow(window);
        if(token){Gdiplus::GdiplusShutdown(token);token=0;}
        return kResultOk;
    }
    tresult PLUGIN_API onWheel(float distance) override {
        if(!window || distance==0)return kResultFalse;
        POINT pt{};GetCursorPos(&pt);ScreenToClient(window,&pt);
        return wheel(int((pt.x-ox)/scale),int((pt.y-oy)/scale),distance>0 ? 1 : -1,(GetKeyState(VK_SHIFT)&0x8000)!=0)
            ? kResultTrue : kResultFalse;
    }
    tresult PLUGIN_API onKeyDown(char16 c,int16 code,int16 mods) override {
        if(!window || mods)return kResultFalse;
        if(c>='a' && c<='z')c-=32;
        int id=c=='M'?19:c=='I'?35:c=='L'?16:c=='K'?33:c=='B'?6:c=='F'?7:c=='P'?8:c=='R'?23:
            c==' ' || code==7 ? 17 : c==27 || code==6 ? 18 : c>='1' && c<='9'?240+c-'1':-1;
        if(id<0)return kResultFalse;
        press(id);return kResultTrue;
    }
    tresult PLUGIN_API onKeyUp(char16,int16,int16) override{return kResultFalse;}
    tresult PLUGIN_API onFocus(TBool) override{return kResultOk;}
    tresult PLUGIN_API getSize(ViewRect* r) override {
        if(!r)return kInvalidArgument;
        *r=size;return kResultOk;
    }
    tresult PLUGIN_API onSize(ViewRect* r) override {
        if(!r || r->getWidth()<=0 || r->getHeight()<=0)return kInvalidArgument;
        size=*r;
        if(window)SetWindowPos(window,nullptr,0,0,size.getWidth(),size.getHeight(),SWP_NOACTIVATE|SWP_NOZORDER|SWP_NOMOVE);
        return kResultOk;
    }
    tresult PLUGIN_API setFrame(IPlugFrame* next) override {
        if(next)next->addRef();
        if(frame)frame->release();
        frame=next;return kResultOk;
    }
    tresult PLUGIN_API canResize() override{return kResultTrue;}
    tresult PLUGIN_API checkSizeConstraint(ViewRect* r) override {
        if(!r)return kInvalidArgument;
        double ratio=std::clamp(std::min(r->getWidth()/1040.0,r->getHeight()/764.0),0.60,3.0);
        r->right=r->left+int(1040*ratio+0.5);r->bottom=r->top+int(764*ratio+0.5);
        return kResultTrue;
    }
};
IPlugView* PLUGIN_API Instrument::createView(FIDString name){
    return name && !std::strcmp(name,ViewType::kEditor) ? new(std::nothrow) Editor(*this) : nullptr;
}
