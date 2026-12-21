// Linux smoke test for the actual editor. No Win32 runtime or audio host needed.
// Only the drawing calls used by View::paint are emulated. The Cairo backend
// antialiases geometry and substitutes Liberation Sans for Segoe UI.
#include "Base.h"
#include "Panel.h"

namespace preview {
struct Text {double x,y,w,h,dx,dy;};
struct Font {double asc,desc,height,dx,dy;};
extern "C" {
P calloc(decltype(sizeof(1)),decltype(sizeof(1)));
void free(P);
I printf(const char*,...);
[[noreturn]] void exit(I);
P cairo_image_surface_create(I,I,I);
I cairo_surface_write_to_png(P,const char*);
void cairo_surface_destroy(P);
P cairo_create(P);
void cairo_destroy(P);
I cairo_status(P);
void cairo_save(P);
void cairo_restore(P);
void cairo_scale(P,double,double);
void cairo_translate(P,double,double);
void cairo_set_source_rgb(P,double,double,double);
void cairo_rectangle(P,double,double,double,double);
void cairo_clip(P);
void cairo_fill(P);
void cairo_fill_preserve(P);
void cairo_arc(P,double,double,double,double,double);
void cairo_new_path(P);
void cairo_move_to(P,double,double);
void cairo_line_to(P,double,double);
void cairo_set_line_width(P,double);
void cairo_set_line_cap(P,I);
void cairo_stroke(P);
void cairo_select_font_face(P,const char*,I,I);
void cairo_set_font_size(P,double);
void cairo_font_extents(P,Font*);
void cairo_text_extents(P,const char*,Text*);
void cairo_show_text(P,const char*);
}

// Single child window and native menu emulation for the callback smoke test.
#define CHECK(expr) do { if(!(expr)){preview::printf("Editor check failed on line %d: %s\n",__LINE__,#expr);preview::exit(1);} } while(0)
struct Window {
 L userdata=0,proc=0;
 P captured=nullptr;
 I x=0,y=0;
} child;
struct Popup {
 I command=0,shown=0;
 bool added[64]{},open=false;
} popup;

enum Kind {Bitmap,Brush,Pen,Typeface};
struct Object {Kind kind; U color; I size,weight; U italic;};
Object stock[]={{Bitmap},{Brush,0xffffff},{Pen,0,1},{Typeface,0,12,400}};
Object* selected[]={stock,stock+1,stock+2,stock+3};
P canvas;
U fg;
I posX,posY;
void color(U c){
 cairo_set_source_rgb(canvas,(c&255)/255.,((c>>8)&255)/255.,((c>>16)&255)/255.);
}
void stroke(){
 color(selected[Pen]->color);
 cairo_set_line_width(canvas,selected[Pen]->size);
 cairo_stroke(canvas);
}
}

extern "C" {
Q SetTimer(P,Q id,U,P){return id;}
I KillTimer(P,Q){return 1;}
P GetProcessHeap(){return nullptr;}
P HeapAlloc(P,U,Q size){return preview::calloc(1,size);}
I HeapFree(P,U,P ptr){preview::free(ptr);return 1;}
P CreateWindowExW(U,const W*,const W*,U,I,I,I w,I h,P,P,P,P){
 CHECK(w==width&&h==height);
 preview::child={};
 return &preview::child;
}
I DestroyWindow(P){return 1;}
L SetWindowLongPtrW(P,I key,L value){
 auto& window=preview::child;
 auto& slot=key==-21?window.userdata:window.proc;
 L old=slot;slot=value;return old;
}
L GetWindowLongPtrW(P,I key){return key==-21?preview::child.userdata:preview::child.proc;}
L CallWindowProcW(Proc,P,U,Q,L){return 0;}
L DefWindowProcW(P,U,Q,L){return 0;}
I InvalidateRect(P,Rect*,I){return 1;}
P SetCapture(P window){P old=preview::child.captured;preview::child.captured=window;return old;}
I ReleaseCapture(){preview::child.captured=nullptr;return 1;}
P CreatePopupMenu(){
 auto& m=preview::popup;
 CHECK(!m.open);
 m.open=true;
 for(auto& flag:m.added)flag=false;
 return &m;
}
I AppendMenuA(P menu,U flags,Q cmd,const char* label){
 auto& m=preview::popup;
 CHECK(menu==&m&&m.open);
 if(!(flags&0x800)){ // skip separators
  CHECK(cmd>0&&cmd<64&&label&&*label&&!m.added[cmd]);
  m.added[cmd]=true;
 }
 return 1;
}
I TrackPopupMenu(P menu,U flags,I,I,I,P owner,Rect*){
 auto& m=preview::popup;
 CHECK(menu==&m&&m.open&&owner==&preview::child);
 CHECK(flags&0x100); // TPM_RETURNCMD
 CHECK(!m.command||m.added[m.command]);
 ++m.shown;
 return m.command;
}
I DestroyMenu(P menu){
 CHECK(menu==&preview::popup&&preview::popup.open);
 preview::popup.open=false;
 return 1;
}
I GetCursorPos(Point* p){*p={preview::child.x,preview::child.y};return 1;}

// Single offscreen canvas. The editor always blits the full bitmap.
P BeginPaint(P,P){return preview::canvas;}
I EndPaint(P,P){return 1;}
P CreateCompatibleDC(P dc){return dc;}
P CreateCompatibleBitmap(P,I,I){return new preview::Object{preview::Bitmap};}
I BitBlt(P,I,I,I,I,P,I,I,U){return 1;}
I DeleteDC(P){return 1;}
P CreateSolidBrush(U c){return new preview::Object{preview::Brush,c};}
P CreatePen(I,I w,U c){return new preview::Object{preview::Pen,c,w?w:1};}
P CreateFontA(I h,I,I,I,I weight,U italic,U,U,U,U,U,U,U,const char*){
 return new preview::Object{preview::Typeface,0,h<0?-h:h,weight,italic};
}
P SelectObject(P,P ptr){
 auto obj=static_cast<preview::Object*>(ptr);
 auto& slot=preview::selected[obj->kind];
 auto old=slot;slot=obj;return old;
}
I DeleteObject(P ptr){delete static_cast<preview::Object*>(ptr);return 1;}
I SetBkMode(P,I){return 1;}
U SetTextColor(P,U c){U old=preview::fg;preview::fg=c;return old;}
I FillRect(P dc,Rect* r,P brush){
 using namespace preview;
 color(static_cast<Object*>(brush)->color);
 cairo_rectangle(dc,r->x,r->y,r->r-r->x,r->b-r->y);
 cairo_fill(dc);return 1;
}
I DrawTextA(P dc,const char* s,I count,Rect* r,U flags){
 using namespace preview;
 char buf[512];
 if(count>=0){
  if(count>=I(sizeof(buf)))return 0;
  for(I i=0;i<count;i++)buf[i]=s[i];
  buf[count]=0;s=buf;
 }
 auto f=selected[Typeface];
 cairo_save(dc);
 cairo_select_font_face(dc,"Liberation Sans",f->italic?1:0,f->weight>=600);
 cairo_set_font_size(dc,f->size);
 Text t;Font metrics;
 cairo_text_extents(dc,s,&t);cairo_font_extents(dc,&metrics);
 double w=r->r-r->x,h=r->b-r->y;
 double left=r->x+((flags&1)?(w-t.dx)/2:(flags&2)?w-t.dx:0);
 double top=r->y+((flags&4)?(h-metrics.asc-metrics.desc)/2:0);
 if(!(flags&256)){
  if(t.dx>w+1)printf("Check label width at %d,%d, %.1f in %.1f px (%s)\n",r->x,r->y,t.dx,w,s);
  cairo_rectangle(dc,r->x,r->y,w,h);cairo_clip(dc);
 }
 color(fg);cairo_move_to(dc,left,top+metrics.asc);cairo_show_text(dc,s);cairo_new_path(dc);
 cairo_restore(dc);return I(h);
}
I MoveToEx(P,I x,I y,P){preview::posX=x;preview::posY=y;return 1;}
I LineTo(P dc,I x,I y){
 using namespace preview;
 cairo_move_to(dc,posX+.5,posY+.5);cairo_line_to(dc,x+.5,y+.5);
 stroke();posX=x;posY=y;return 1;
}
I Ellipse(P dc,I x,I y,I r,I b){
 using namespace preview;
 if(r<=x+1||b<=y+1)return 0;
 cairo_save(dc);cairo_translate(dc,(x+r)*.5,(y+b)*.5);
 cairo_scale(dc,(r-x-1)*.5,(b-y-1)*.5);
 cairo_arc(dc,0,0,1,0,6.283185307179586);
 cairo_restore(dc);
 color(selected[Brush]->color);cairo_fill_preserve(dc);stroke();return 1;
}
}

int main(){
 using namespace preview;
 Controller c;View v;v.owner=&c;v.hwnd=&child;child.userdata=L(&v);
 auto click=[&](int x,int y){View::callback(&child,0x201,1,x|(y<<16));View::callback(&child,0x202,0,x|(y<<16));};
 short buf[1024];c.audio(buf,512);for(auto s:buf)CHECK(!s);
 click(711,32);CHECK(!c.value(35));
 for(int k=0;k<6;k++){
  click(40+122*k,615);CHECK(c.patch==k);
  for(int j=0;j<22;j++)CHECK(absval(c.value(j)-norm(j,sounds[k][j]))<.00001);
  int peak=0;for(int n=0;n<40;n++){c.audio(buf,512);for(auto s:buf)if(s>peak)peak=s;}
  CHECK(peak>10);printf("%s %d\n",patches[k],peak);
 }
 click(36,615);View::callback(&child,0x100,27,0);c.audio(buf,512);for(auto s:buf)CHECK(!s);
 return 0;
}
