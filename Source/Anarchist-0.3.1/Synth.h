#pragma once
#include "Tables.h"
extern "C" { double sin(double); double cos(double); double pow(double,double); double exp(double); double tanh(double); double tan(double); double log(double); }
using U=unsigned; using I=int; using L=long long; using Q=unsigned long long;
double limit(double x,double lo=0,double hi=1){return x>=lo?(x>hi?hi:x):lo;}
double absval(double x){return x<0?-x:x;}
constexpr double tau=6.283185307179586;
const char* const modes[]={"Keys","Trigger","Drone"};
const char* const shapes[]={"Sine","Triangle","Rise","Fall","Square","S & H"};
const char* const divs[]={"Free","1/32","1/16 T","1/16","1/8 T","1/8","1/8 D","1/4","1/4 D","1/2","1 bar","2 bars","4 bars"};
const double periods[]={1,.125,1./6,.25,1./3,.5,.75,1,1.5,2,4,8,16};
const char* const toggle[]={"Off","On"};
const char* const destinations[]={"Off","Wave","Pitch","Mix","Detune","Freq 1","Res 1","Freq 2","Res 2","Alias","Redux","Gain","Amp"};
const char* const patches[]={"Black tide","Civil unrest","Dead channel","Slow fracture","Wire swarm","Bare carrier"};
struct Spec{const char* name; const char* unit;double lo,hi,init;int steps; const char*const* choices;};
#define RATE(a) {a " rate","Hz",.01,50,0,-1},{a " shape","",0,5,0,5,shapes},{a " depth","%",0,100}
const Spec params[]={
 {"Pitch","Hz",1,500,0,-1},{"Detune","Hz",-5,5},{"Mix","%",0,100},{"Wave","",0,88},{"Sub","",0,1,0,1,toggle},
 {"Freq 1","Hz",100,4500},{"Res 1","%",0,100},{"Alias","Hz",400,18000,0,-1},{"Redux","bits",1,11,0,10},
 {"Freq 2","Hz",80,15000,0,-1},{"Res 2","Q",1.5,5},{"Gain","x",1,100,0,-1},{"Expression","%",0,100},
 RATE("LFO 1"),RATE("LFO 2"),RATE("LFO 3"),
 {"Mode","",0,2,0,2,modes},{"Attack","ms",.5,2000,4,-1},{"Release","ms",2,6000,130,-1},{"Velocity","%",0,100,75},
 {"Glide","ms",0,1000,0},{"Retrigger","",0,1,1,1,toggle},
 {"LFO 1 sync","",0,12,0,12,divs},{"LFO 2 sync","",0,12,0,12,divs},{"LFO 3 sync","",0,12,0,12,divs},
 {"Vol","dB",-60,0,-15},{"Bend","st",-2,2,0},{"Follow play","",0,1,0,1,toggle},
 {"Velocity tone","%",0,100,0},{"Bypass","",0,1,0,1,toggle},
 {"LFO 1 target","",0,12,5,12,destinations},
 {"LFO 2 target","",0,12,7,12,destinations},
 {"LFO 3 target","",0,12,12,12,destinations}};
constexpr int N=sizeof(params)/sizeof(Spec);
double plain(int i,double x){
 auto& a=params[i];x=limit(x);
 if(a.steps==-1)return a.lo*pow(a.hi/a.lo,x);
 double d=(a.hi-a.lo)*x;return a.lo+(a.steps>0?int(d+.5):d);
}
double norm(int i,double x){
 auto& a=params[i];x=limit(x,a.lo,a.hi);
 return limit(a.steps==-1?log(x/a.lo)/log(a.hi/a.lo):(x-a.lo)/(a.hi-a.lo));
}
double initial(int i){return norm(i,i<22?sounds[0][i]:params[i].init);}
struct Voice{
 double sr=48000,bpm=120,p[N]{},target[N]{},phase[5]{},random[5]{},delay[2048]{},z[4]{};
 double tick=0,held=0,ic1=0,ic2=0,dc=0,env=0,velocity=1,ratio=1,smooth=0;
 int di=0,size=0,count=0;U frame=0,seed=23;bool run=false;
 // Fleeting weights allow a short crossfade when a route changes, even if it
 // changes again before the previous fade has completed.
 double weights[3][13]{};
 int ramp=0;
 struct Note{int key,id,ch;double vel;};Note keys[128]{};
 void set(int i,double val){
  double next=plain(i,val);
  if(i>=36 && target[i]!=next)ramp=int(sr*.006+.5);
  target[i]=next;
 }
 void reset(double rate){
  sr=rate;size=int(sr*128/44100+.5);if(size>2048)size=2048;
  smooth=1-exp(-16/(sr*.012));for(auto& x:delay)x=0;for(auto& x:z)x=0;
  for(int j=0;j<N;j++)p[j]=target[j];
  ramp=0;
  for(int i=0;i<3;i++)for(int j=0;j<=12;j++)weights[i][j]=(j==int(target[36+i]));
  for(auto& x:phase)x=0;
  phase[1]=.17;phase[3]=.25;seed=23;random[2]=.31;random[3]=-.42;random[4]=.66;
  tick=held=ic1=ic2=dc=env=0;velocity=ratio=1;di=count=frame=0;run=false;
 }
 void note(bool on,int key,double vel,int id,int ch){
  if(key<0||key>127)return;
  for(int j=count-1;j>=0;j--)if((id>=0?keys[j].id==id:keys[j].key==key&&keys[j].ch==ch)){
   for(int k=j;k<count-1;k++)keys[k]=keys[k+1];
   --count;break;
  }
  if(on){
   if(count==128)--count;
   keys[count++]={key,id,ch,limit(vel)};
   if(target[27]>.5&&target[22]!=2){
    phase[0]=phase[2]=phase[3]=phase[4]=0;phase[1]=.17;
    if(env<.0001){di=0;for(int i=0;i<size;i++)delay[i]=0;for(auto& x:z)x=0;tick=held=ic1=ic2=dc=0;}
   }
  }
  if(count)velocity=keys[count-1].vel;
 }
 double osc(int i,double hz,int type=0,double waveOffset=0){
  double x=phase[i]+hz/sr;
  if(x>=1){seed=seed*1664525u+1013904223u;random[i]=seed/2147483648.-1;}
  phase[i]=x=x-int(x);
  if(i<2){
   double pos=limit(p[3]+waveOffset,0,88);int index=pos>=88?87:int(pos),j=int(x*512);
   double mix=pos-index,t=x*512-j;auto a=waves[index],b=waves[index+1];
   return (1-mix)*(a[j]+t*(a[j+1]-a[j]))+mix*(b[j]+t*(b[j+1]-b[j]));
  }
  switch(type){case 0:return sin(tau*x);case 1:return 1-4*absval(x-.5);case 2:return x*2-1;case 3:return 1-2*x;case 4:return x<.5?1:-1;default:return random[i];}
 }
 double mod(int i){
  int j=13+3*i,d=int(target[28+i]);
  return osc(2+i,d?bpm/(60*periods[d]):p[j],int(target[j+1]))*p[j+2];
 }
 void route(double (&m)[13]){
  // Each LFO always advances, including while Off. Sum first, then clip to
  // one full-scale bipolar excursion. Base knob values remain untouched.
  for(int i=0;i<3;i++){
   int dest=int(target[36+i]);
   double value=mod(i);
   if(!ramp){m[dest]+=value;continue;}
   for(int j=0;j<=12;j++){
    double& w=weights[i][j];
    double want=(j==dest);
    w=ramp==1?want:w+(want-w)/ramp;
    m[j]+=w*value;
   }
  }
  if(ramp)--ramp;
  m[0]=0;
  for(int j=1;j<=12;j++)m[j]=limit(m[j],-100.,100.);
 }
 double sample(){
  if(!(frame++&15))for(int j=0;j<N;j++)p[j]+=(target[j]-p[j])*smooth;
  bool drone=target[22]==2,gate=drone?(target[33]<.5||run):count>0;
  double vel=drone?1:velocity,level=gate?(1-(1-vel)*p[25]*.01):0;
  env+=(level-env)*(1-exp(-5000/(sr*(level>env?p[23]:p[24]))));
  if(!gate&&env<1e-7)env=0;
  double want=target[22]==0?(count?pow(2.,(keys[count-1].key-33)/12.):ratio):1;
  ratio=p[26]<.05?want:ratio+(want-ratio)*(1-exp(-5000/(sr*p[26])));
  double m[13]{};
  // Original patches advance the two oscillators before any LFO. Preserve
  // that ordering, including the shared random sequence for sample & hold.
  bool early=ramp>0;
  for(int i=0;i<3;i++){
   int dest=int(target[36+i]);
   if(dest==1||dest==2||dest==4)early=true;
  }
  if(early)route(m);
  double hz=limit(p[0]*ratio*pow(2.,p[32]/12+m[2]*.01),.01,.42*sr);
  double detune=limit(p[1]+m[4]*.05,-5,5);
  double a=osc(0,hz,0,m[1]*.44),b=osc(1,limit(hz+detune,.01,.44*sr)/(1+p[4]),0,m[1]*.44);
  if(!early)route(m);
  double l=m[5],r=m[7],v=m[12],expr=limit(p[12]+p[34]*vel,0,100);
  double mix=limit(p[2]+m[3],0,100),feedback=limit(p[6]+m[6],0,100);
  double x=limit(.5*(a+mix*.01*b)+.00007*feedback*feedback*delay[di],-1,1);
  double w=tau*limit(p[5]+44*(expr+l),300,4000)/sr,al=sin(w)*.7071,A=(1-al)/(1+al),B=-2*cos(w)/(1+al),y=x;
  for(int j=0;j<4;j+=2){double q=A*y+z[j];z[j]=B*(y-q)+z[j+1];z[j+1]=y-A*q;y=q;}
  y=delay[di]=.5*(x+y);if(++di>=size)di=0;
  double alias=m[9]==0?p[7]:limit(p[7]*pow(2.,-.03*m[9]),400,18000);
  tick+=alias/sr;
  if(tick>=1){
   tick-=int(tick);
   int bits=int(limit(target[8]-.1*m[10],1,11)+.5);
   int steps=(1<<bits)-1;
   held=2.*int(limit(.5+.5*y)*steps+.5)/steps-1;
  }
  double f=limit(limit(p[9]+149.2*expr,0,15000)*pow(2.,r*.03),1,.44*sr);
  double g=tan(.5*tau*f/sr),k=1/limit(p[10]+m[8]*.035,1.5,5);
  double u=(ic1+g*(held-ic2))/(1+g*(g+k)),lp=ic2+g*u;
  ic1=2*u-ic1;ic2=2*lp-ic2;
  double gain=m[11]==0?p[11]:limit(p[11]*pow(2.,m[11]*.03),1,100);
  double sig=tanh(lp*limit(1+v*.01)*gain);dc+=(sig-dc)*40/sr;
  return target[35]||p[31]<-59.99?0:.8*tanh(sig-dc)*env*pow(10.,p[31]/20.);
 }
};
