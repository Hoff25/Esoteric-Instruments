// Fixed-size Win32 child editor. GDI drawing uses a memory bitmap.
struct Rect{int x,y,r,b;};
using Proc=L(*)(P,U,Q,L);
IMPORT P CreateWindowExW(U,const W*,const W*,U,I,I,I,I,P,P,P,P);
IMPORT I DestroyWindow(P);
IMPORT L SetWindowLongPtrW(P,I,L);
IMPORT L GetWindowLongPtrW(P,I);
IMPORT L CallWindowProcW(Proc,P,U,Q,L);
IMPORT L DefWindowProcW(P,U,Q,L);
IMPORT I InvalidateRect(P,Rect*,I);
IMPORT P SetCapture(P);
IMPORT Q SetTimer(P,Q,U,P);
IMPORT I KillTimer(P,Q);
IMPORT I ReleaseCapture();
IMPORT P BeginPaint(P,P);
IMPORT I EndPaint(P,P);
IMPORT I FillRect(P,Rect*,P);
IMPORT I DrawTextA(P,const char*,I,Rect*,U);
IMPORT P CreateCompatibleDC(P);
IMPORT P CreateCompatibleBitmap(P,I,I);
IMPORT I BitBlt(P,I,I,I,I,P,I,I,U);
IMPORT I DeleteDC(P);
IMPORT P CreateSolidBrush(U);
IMPORT P SelectObject(P,P);
IMPORT I DeleteObject(P);
IMPORT I SetBkMode(P,I);
IMPORT U SetTextColor(P,U);
IMPORT P CreateFontA(I,I,I,I,I,U,U,U,U,U,U,U,U,const char*);
IMPORT P CreatePen(I,I,U);
IMPORT I MoveToEx(P,I,I,P);
IMPORT I LineTo(P,I,I);
IMPORT I Ellipse(P,I,I,I,I);
void Controller::redraw(){if(window)InvalidateRect(window,nullptr,0);}
#include "Layout.h"
struct Point{I x,y;};
IMPORT P CreatePopupMenu();
IMPORT I AppendMenuA(P,U,Q,const char*);
IMPORT I TrackPopupMenu(P,U,I,I,I,P,Rect*);
IMPORT I DestroyMenu(P);
IMPORT I GetCursorPos(Point*);
constexpr U rgb(U c){return (c>>16)|(c&0xff00)|((c&255)<<16);}
constexpr U bg=rgb(0x101213),panel=rgb(0x1a1d1e),ink=rgb(0xe8ebe7),dim=rgb(0xa7b0b1),lime=rgb(0xc0f55b),orange=rgb(0xff9869),mint=rgb(0x70daca),purple=rgb(0xbfadfe),line=rgb(0x41494b);
void box(P dc,int x,int y,int w,int h,U c){Rect r{x,y,x+w,y+h};P brush=CreateSolidBrush(c);FillRect(dc,&r,brush);DeleteObject(brush);}
void text(P dc,int x,int y,int w,int h,const char* str,U c,P font,U align=1){
 P o=SelectObject(dc,font);SetTextColor(dc,c);Rect r{x,y,x+w,y+h};DrawTextA(dc,str,-1,&r,align|4|32|2048);SelectObject(dc,o);
}
struct View{
 Controller* owner=nullptr;P hwnd=nullptr;
 int drag=-1,startY=0;double startValue=0;
 int page=2;
 // Oscilloscope and the momentary ribbon occupy the left display. The dark
 // section on the right is the hardware menu translated to mouse selection.
 void displayArea(P dc,P regular,P small){
  constexpr U glass=rgb(0x0a1413),graticule=rgb(0x1e322d),trace=rgb(0x99f4ba);
  box(dc,14,62,408,98,glass);
  for(int x=26;x<=410;x+=32)box(dc,x,86,1,69,graticule);
  for(int y=88;y<=152;y+=16)box(dc,26,y,385,1,graticule);
  auto& r=owner->port.frame;
  int peak=0,start=0;
  bool live=owner->port.age<6;
  if(live)for(int j=0;j<display::count;j++){
   int a=r.samples[j];if(a<0)a=-a;if(a>peak)peak=a;
  }
  bool preview=peak<5;
  if(!preview)for(int j=1;j<600;j++)
   if(r.samples[j-1]<=0&&r.samples[j]>0){start=j;break;}
  text(dc,26,63,240,21,preview?"WAVE PREVIEW":"OUTPUT    /    LIVE",trace,small,0);
  text(dc,260,63,150,21,preview?"OSC A":"AUTO SCALE",dim,small,2);
  double wave=plain(3,owner->value(3));int n=int(wave);if(n>87)n=87;
  P pen=CreatePen(0,2,trace);auto previous=SelectObject(dc,pen);
  for(int x=0;x<=384;x++){
   int j=(x*4)&511;double a=preview?(waves[n][j]+(wave-n)*(waves[n+1][j]-waves[n][j])):
       (r.samples[start+x*3]+r.samples[start+x*3+1]+r.samples[start+x*3+2])/(3.*peak);
   int y=int(120.5-32*limit(a,-1,1));if(!x)MoveToEx(dc,26,y,nullptr);else LineTo(dc,26+x,y);
  }
  SelectObject(dc,previous);DeleteObject(pen);
  box(dc,14,164,408,26,panel);text(dc,25,164,72,26,"EXPR",drag==12?mint:dim,small,0);
  box(dc,82,176,327,2,line);
  for(int j=0;j<=32;j++)box(dc,82+(326*j)/32,171+(j%4?3:0),1,j%4?6:12,line);
  int dist=int(326*owner->value(12));
  if(dist)box(dc,82,176,dist,2,mint);
  box(dc,80+dist,169,5,16,mint);
  box(dc,438,62,306,128,panel);
  const char* tabs[]={"MODE","SYNC","ROUTE"};
  const char* sources[]={"LFO 1","LFO 2","LFO 3"};
  for(int i=0;i<3;i++){
   int x=438+i*102;
   box(dc,x,62,101,28,page==i?purple:rgb(0x26282f));
   text(dc,x,62,101,28,tabs[i],page==i?bg:ink,small);
   int y=93+i*32;
   if(page==0){
    bool selected=i==int(plain(22,owner->value(22)));
    text(dc,451,y,123,30,modes[i],selected?lime:ink,regular,0);
    if(selected)box(dc,438,y+6,3,18,lime);
    if(i==2){
     box(dc,590,y+3,146,24,rgb(0x26282f));
     text(dc,590,y+3,146,24,owner->value(33)>=.5?"Space gate ON":"Space gate OFF",owner->value(33)>=.5?lime:dim,small);
    }
   }else{
    int p=(page==1?28:36)+i;
    text(dc,451,y,109,30,sources[i],ink,regular,0);
    text(dc,570,y,135,30,params[p].choices[int(plain(p,owner->value(p)))],purple,regular,2);
    box(dc,718,y+13,9,1,dim);box(dc,720,y+15,5,1,dim);box(dc,722,y+17,1,1,dim);
   }
   if(i!=2)box(dc,450,y+30,282,1,rgb(0x2a2e30));
  }
 }
 bool select(int x,int y,P w){
  if(x>=14&&x<422&&y>=164&&y<190){
   drag=12;startValue=owner->value(12);SetCapture(w);
   owner->gesture(12,(x-82)/326.,true,false);return true;
  }
  if(y>=601&&y<629&&x>=14&&x<744){owner->load((x-14)/122);return true;}
  if(x<438||x>=744)return false;
  if(y>=62&&y<90){page=(x-438)/102;owner->redraw();return true;}
  if(y>=93&&y<189){
   int row=(y-93)/32;
   if(page==0){
    if(row==2&&x>=590)owner->gesture(33,owner->value(33)>=.5?0:1);
    else owner->gesture(22,norm(22,row));
   }else menu(page==1?13+3*row:36+row);
   return true;
  }
  if(y>=198&&y<598&&(y-198)%136<23){
   page=2;owner->redraw();menu(36+(y-198)/136);return true;
  }
  return false;
 }
 void paint(){
  alignas(8) B ps[96]{};auto screen=BeginPaint(hwnd,ps);auto dc=CreateCompatibleDC(screen);
  auto bitmap=CreateCompatibleBitmap(screen,width,height);auto old=SelectObject(dc,bitmap);
  SetBkMode(dc,1);box(dc,0,0,width,height,bg);
  auto font=[](int h,int weight,int italic=0){return CreateFontA(-h,0,0,0,weight,italic,0,0,1,0,0,5,0,"Segoe UI");};
  P large=font(30,900,1),regular=font(13,600),small=font(12,600);
  for(int j=0;j<3;j++)for(int k=0;k<25;k++)box(dc,26+j*11-k/2,19+k,8,1,lime);
  text(dc,64,7,202,45,"ANARCHIST",ink,large,0);
  text(dc,265,14,245,34,"ESOTERIC INSTRUMENTS",dim,small,0);
  for(int j=0;j<2;j++){
   int x=switchX(j);
   bool on=(owner->value(switchID(j))>=.5) != (j==1);
   text(dc,x,14,39,34,j?"PWR":"SUB",on?ink:dim,regular,0);
   box(dc,x+40,20,46,22,line);box(dc,x+41,21,44,20,panel);
   box(dc,x+(on?63:44),24,18,14,on?lime:dim);
  }
  displayArea(dc,regular,small);
  const char* labels[]={"OSCILLATORS","LFO 1","PHASER    +    FILTER","LFO 2","CRUSH    +    OUTPUT","LFO 3"};
  U accent[]={lime,purple,mint,purple,orange,purple};
  for(int b=0;b<6;b++){
   int x=(b&1)?438:14,y=198+136*(b/2),w=(b&1)?306:408;
   box(dc,x,y,w,128,panel);
   box(dc,x,y+7,3,12,accent[b]);
   text(dc,x+13,y+1,w-24,24,labels[b],accent[b],small,0);
   if(b&1){
    int i=36+b/2;
    text(dc,x+64,y+1,174,24,destinations[int(plain(i,owner->value(i)))],dim,small,0);
    box(dc,x+56,y+8,1,10,line);
   }
  }
  for(int j=0;j<slots;j++){
   int cx=dialX(j),cy=dialY(j),id=grid[j].id,i=effective(id);
   U c=accent[j/7*2+(j%7>=4)];
   text(dc,cx-49,cy-53,98,20,grid[j].label,ink,regular);
   double val=owner->value(i),angle=turn(i,val);
   P brush=CreateSolidBrush(rgb(0x303638)),pen=CreatePen(0,1,bg);
   auto ob=SelectObject(dc,brush),op=SelectObject(dc,pen);
   Ellipse(dc,cx-21,cy-21,cx+22,cy+22);
   SelectObject(dc,ob);DeleteObject(brush);SelectObject(dc,op);DeleteObject(pen);
   for(int a=0;a<2;a++){
    P p=CreatePen(0,3,a?c:line);auto prev=SelectObject(dc,p);
    for(int h=0;h<=56;h++){
     double rad=((a?angle:1)*h/56.-.5)*4.7;
     int X=int(cx+26*sin(rad)+.5),Y=int(cy-26*cos(rad)+.5);
     if(h)LineTo(dc,X,Y);else MoveToEx(dc,X,Y,nullptr);
    }
    if(a){double rad=(angle-.5)*4.7;
     MoveToEx(dc,cx+int(6*sin(rad)),cy-int(6*cos(rad)),nullptr);
     LineTo(dc,cx+int(18*sin(rad)),cy-int(18*cos(rad)));
    }
    SelectObject(dc,prev);DeleteObject(p);
   }
   char buf[64];format(buf,i,val);
   int n=0;bool decimal=false;
   while(buf[n]){if(buf[n]=='.')decimal=true;++n;}
   if(decimal){
    while(n&&buf[n-1]=='0')--n;
    if(n&&buf[n-1]=='.')--n;
    buf[n]=0;
   }
   if(*params[i].unit){
    if(i!=11&&*params[i].unit!='%')buf[n++]=' ';
    copy(buf+n,params[i].unit,12);
   }
   text(dc,cx-49,cy+25,98,21,buf,i==id?dim:c,regular);
  }
  for(int k=0;k<6;k++){
   int x=14+k*122;bool selected=k==owner->patch;
   box(dc,x,601,120,28,selected?lime:panel);
   text(dc,x,601,120,28,patches[k],selected?bg:ink,regular);
  }
  DeleteObject(regular);DeleteObject(small);DeleteObject(large);
  BitBlt(screen,0,0,width,height,dc,0,0,0xCC0020);SelectObject(dc,old);DeleteObject(bitmap);DeleteDC(dc);EndPaint(hwnd,ps);
 }
 int effective(int i){
  int d=division(i);
  return d>=0&&plain(d,owner->value(d))>=1?d:i;
 }
 void finish(){
  if(drag<0)return;
  int i=drag;drag=-1;
  if(i==12)owner->gesture(12,startValue,false,false);

  ReleaseCapture();
 }
 void menu(int i){
  Point pt{};if(!GetCursorPos(&pt))return;
  P m=CreatePopupMenu();if(!m)return;
  int d=division(i);
  bool routing=i>=36&&i<39;
  if(routing){
   int current=int(plain(i,owner->value(i)));
   for(int k=0;k<=12;k++)AppendMenuA(m,k==current?8:0,40+k,destinations[k]);
  }else if(d>=0){
   int current=int(plain(d,owner->value(d)));
   for(int k=0;k<=12;k++)AppendMenuA(m,k==current?8:0,20+k,k?divs[k]:"Free (Hz)");
  }else{
   int current=int(plain(22,owner->value(22)));
   for(int k=0;k<3;k++)AppendMenuA(m,k==current?8:0,10+k,modes[k]);
   AppendMenuA(m,owner->value(33)>=.5?8:0,13,"Space gate (Drone)");
   AppendMenuA(m,0x800,0,nullptr);
   for(int k=0;k<6;k++)AppendMenuA(m,0,1+k,patches[k]);
  }
  int cmd=TrackPopupMenu(m,0x182,pt.x,pt.y,0,hwnd,nullptr);
  DestroyMenu(m);if(!hwnd||!cmd)return;
  if(routing){
   if(cmd>=40&&cmd<=52)owner->gesture(i,norm(i,cmd-40));
  }else if(d>=0){
   if(cmd>=20&&cmd<=32)owner->gesture(d,norm(d,cmd-20));
  }else if(cmd>=10&&cmd<=12)owner->gesture(22,norm(22,cmd-10));
  else if(cmd==13)owner->gesture(33,owner->value(33)>=.5?0:1);
  else if(cmd>=1&&cmd<=6)owner->load(cmd-1);
 }
 static L callback(P w,U msg,Q flags,L pos){
  auto t=(View*)GetWindowLongPtrW(w,-21);if(!t)return DefWindowProcW(w,msg,flags,pos);
  auto c=t->owner;int x=short(pos),y=short(pos>>16);
  if(msg==0x113&&flags==1){c->capture.snapshot(c->port.frame);c->redraw();return 0;}
  if(msg==0x100||msg==0x101){
   bool down=msg==0x100;if(down&&(pos&(1LL<<30)))return 0;
   if(flags==27&&down)c->gesture(35,1);
   const char* keys="ZSXDCVGBHNJM,";
   int key=flags==32?33:-1;
   for(int j=0;j<12;j++)if(flags==U(keys[j]))key=33+j;
   if(flags==32)c->voice.run=down;
   if(key>=0)c->voice.note(down,key,1,int(flags),0);
   return 0;
  }
  if(msg==8){c->voice.run=false;c->voice.count=0;t->finish();}
  if(msg==15){t->paint();return 0;}if(msg==20)return 1;
  if(msg==0x205){t->finish();t->menu(hit(x,y));return 0;}
  if(msg==0x201||msg==0x203){
   t->finish();
   if(msg==0x201){
    bool handled=t->select(x,y,w);
    if(handled)return 0;
   }
   int id=hit(x,y);if(id<0)return 0;
   if(id==4||id==35){if(msg==0x201)c->gesture(id,c->value(id)>=.5?0:1);return 0;}
   int i=t->effective(id);
   if(msg==0x203){c->gesture(i,initial(i));return 0;}
   t->drag=i;t->startValue=turn(i,c->value(i));t->startY=y;
   SetCapture(w);return 0;
  }
  if(msg==0x200&&t->drag>=0){
   if(t->drag==12){c->gesture(12,(x-82)/326.,false,false);return 0;}
   double scale=(flags&4)&&params[t->drag].steps<=0?1800.:180.;
   c->gesture(t->drag,fromTurn(t->drag,t->startValue+(t->startY-y)/scale),false,false);return 0;
  }
  if(msg==0x202||msg==0x215||msg==0x1f){t->finish();return 0;}
  if(msg==0x82){t->finish();c->window=t->hwnd=nullptr;}
  return DefWindowProcW(w,msg,flags,pos);
 }
};
