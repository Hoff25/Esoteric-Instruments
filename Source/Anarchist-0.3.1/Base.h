#include "Synth.h"
using P=void*;using W=char16_t;using B=unsigned char;
#define IMPORT extern "C"
void* operator new(decltype(sizeof(1)),P p)noexcept{return p;}
template<class C>void copy(C* dst,const char* s,int n=128){int i=0;while(i<n-1&&s[i]){dst[i]=s[i];i++;}dst[i]=0;}
bool equal(const char* x,const char* y){if(!x||!y)return false;while(*x&&*x==*y){++x;++y;}return *x==*y;}
void number(char* out,double x,int decimals){
 if(x<0){*out++='-';x=-x;}int mul=1;for(int j=0;j<decimals;j++)mul*=10;
 int n=int(x*mul+.5),whole=n/mul,p=1;while(p<=whole/10)p*=10;
 while(p){*out++='0'+whole/p%10;p/=10;}
 if(decimals)*out++='.';
 while(mul>1){mul/=10;*out++='0'+n/mul%10;}*out=0;
}
void format(char* buf,int i,double x){
 auto& a=params[i];double y=plain(i,x);
 if(a.choices)copy(buf,a.choices[int(y)],48);
 else number(buf,y,a.steps>0||absval(y)>=100?0:(absval(y)<1?3:(absval(y)<10?2:1)));
}
namespace display {
constexpr int count=1800;
struct Frame {U serial=0;short samples[count]{};};
struct Ring {
 static_assert(__atomic_always_lock_free(sizeof(short),0)&&__atomic_always_lock_free(sizeof(U),0));
 short samples[4096]{};U head=0;
 int stride=2,used=0;double sum=0;
 void configure(double hz){stride=int(hz/22050+.5);if(stride<1)stride=1;sum=0;used=0;}
 void push(double x){
  sum+=x;
  if(++used==stride){
   U pos=__atomic_load_n(&head,__ATOMIC_RELAXED);
   __atomic_store_n(&samples[pos&4095],short(32767*limit(sum/used,-1,1)),__ATOMIC_RELAXED);
   __atomic_store_n(&head,pos+1,__ATOMIC_RELEASE);sum=0;used=0;
  }
 }
 bool snapshot(Frame& out){
  U pos=__atomic_load_n(&head,__ATOMIC_ACQUIRE);
  if(pos==out.serial)return false;
  for(U i=0;i<count;i++)out.samples[i]=__atomic_load_n(&samples[(pos-count+i)&4095],__ATOMIC_RELAXED);
  if(__atomic_load_n(&head,__ATOMIC_ACQUIRE)-pos>4096-count)return false;
  out.serial=pos;return true;
 }
};

}
struct Controller {
 P window=nullptr; int patch=0;
 double x[N]; Voice voice; display::Ring capture;
 struct {display::Frame frame;int age=0;}port;
 void redraw();
 Controller(){
  for(int i=0;i<N;i++){x[i]=initial(i);voice.set(i,x[i]);}
  gesture(22,1);gesture(35,1);voice.reset(48000);
 }
 double value(int i){return x[i];}
 void gesture(int i,double v,bool=true,bool=true){
  x[i]=norm(i,plain(i,v));voice.set(i,x[i]);redraw();
 }
 void load(int k){
  patch=k;for(int i=0;i<22;i++)gesture(i,norm(i,sounds[k][i]));
 }
 void audio(short* data,int n){
  for(int j=0;j<n;j++){
   double y=voice.sample();capture.push(y);data[j*2]=data[j*2+1]=short(32767*limit(y,-1,1));
  }
 }
};
