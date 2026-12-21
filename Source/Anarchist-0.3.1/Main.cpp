#include "Base.h"
#include "Panel.h"
struct Class {U style;Proc fn;I extra,bytes;P instance,icon,cursor,bg;const W* menu;const W* name;};
struct Format{unsigned short type,channels;U rate,bytes;unsigned short align,bits,ext;};
struct Header{P data;U length,recorded;Q user;U flags,loops;P next;Q reserved;};
static_assert(sizeof(Header)==48&&sizeof(Class)==72);
IMPORT P GetModuleHandleW(P);
IMPORT void ExitProcess(U);
IMPORT unsigned short RegisterClassW(Class*);
IMPORT I GetMessageW(P,P,U,U);
IMPORT L DispatchMessageW(P);
IMPORT void PostQuitMessage(I);
IMPORT I ShowWindow(P,I);
IMPORT I AdjustWindowRect(Rect*,U,I);
IMPORT P LoadCursorW(P,P);
IMPORT I MessageBoxW(P,const W*,const W*,U);
IMPORT U waveOutOpen(P*,U,Format*,Q,Q,U);
IMPORT U waveOutPrepareHeader(P,Header*,U);
IMPORT U waveOutWrite(P,Header*,U);
IMPORT U waveOutReset(P);
IMPORT U waveOutUnprepareHeader(P,Header*,U);
IMPORT U waveOutClose(P);
alignas(16) B mem[sizeof(Controller)],vm[sizeof(View)];
Controller* synth;
P device;
Header headers[6];
short pcm[6][1024];
void error(){MessageBoxW(nullptr,u"Cannot open the window or default audio output. Check your Windows sound device.",u"Anarchist",16);ExitProcess(1);}
void fill(Header* h){
 synth->audio((short*)h->data,512);
 if(waveOutWrite(device,h,sizeof(Header)))error();
}
L event(P w,U m,Q f,L l){
 if(m==0x3bd&&P(f)==device){
  for(auto& h:headers)if(&h==(Header*)l&&(h.flags&1))fill(&h);
  return 0;
 }
 if(m==2){KillTimer(w,1);PostQuitMessage(0);return 0;}
 return View::callback(w,m,f,l);
}
extern "C" void start(){
 synth=new(mem)Controller;auto v=new(vm)View;v->owner=synth;
 P inst=GetModuleHandleW(nullptr);
 Class wc{8,event,0,0,inst,nullptr,LoadCursorW(nullptr,P(32512)),nullptr,nullptr,u"EI.Anarchist"};
 if(!RegisterClassW(&wc))error();
 U style=0xca0000;Rect box{0,0,width,height};AdjustWindowRect(&box,style,0);
 P w=CreateWindowExW(0,wc.name,u"ANARCHIST   /   PWR to play   ·   Esc to mute   ·   120 BPM",style,int(0x80000000),0,box.r-box.x,box.b-box.y,nullptr,nullptr,inst,nullptr);
 if(!w)error();
 v->hwnd=synth->window=w;SetWindowLongPtrW(w,-21,L(v));
 Format fmt{1,2,48000,192000,4,16,0};
 if(waveOutOpen(&device,~0u,&fmt,Q(w),0,0x30000))error();
 for(int i=0;i<6;i++){
  auto& h=headers[i];h.data=pcm[i];h.length=sizeof(pcm[i]);
  if(waveOutPrepareHeader(device,&h,sizeof(h)))error();
  fill(&h);
 }
 SetTimer(w,1,42,nullptr);ShowWindow(w,5);
 Q message[10]{};
 while(GetMessageW(message,nullptr,0,0)>0)DispatchMessageW(message);
 waveOutReset(device);for(auto& h:headers)waveOutUnprepareHeader(device,&h,sizeof(h));
 waveOutClose(device);ExitProcess(0);
}
