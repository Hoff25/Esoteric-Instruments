// SPDX-License-Identifier: AGPL-3.0-only
// Original algorithms. All delay memories are allocated once, with constant-time invalidation.
const dirtSample=new Float32Array(4096);
for(let j=0;j<4096;j++){
 const u=(j*147+((j*j)>>4))&255, v=(j^(j>>2)^(j*61))&63;
 dirtSample[j]=(u-128)/188+(v-32)/92;
}
function sat(x){const q=x*x;return x*(27+q)/(27+9*q)}
function fold(x){return x>3?1:x< -3?-1:sat(x)}
function frac(buf,x){
 const n=x|0;
 const a=buf.read(n);
 return a+(buf.read(n+1)-a)*(x-n);
}
class Filter {
 constructor(){this.x=this.y=0;}
 clear(){this.x=this.y=0}
 run(x,g,k,type){
  const bp=(this.x+g*(x-this.y))/(1+g*(g+k)),lp=this.y+g*bp;
  this.x=quiet(2*bp-this.x);this.y=quiet(2*lp-this.y);
  return type===0?lp:type===1?x-k*bp-lp:type===2?bp:x+.7*bp;
 }
}
class Processor {
 constructor(rate){
  this.rate=rate; this.mem=[new Line(Math.ceil(3.2*rate)+4),new Line(Math.ceil(3.2*rate)+4)];
  this.f=[new Filter(),new Filter(),new Filter(),new Filter()];
  this.room=[1201,1559,1879,2269,2819,3313].map(x=>new Line(Math.floor(x*rate/48000)));
  this.z=new Float64Array(24);
  this.kind=0;this.clear();
 }
 clear(){
  this.z.fill(0);this.f[0].clear();this.f[1].clear();this.f[2].clear();this.f[3].clear();
  for(let n=0;n<6;n++)this.room[n].clear();
  this.mem[0].clear();this.mem[1].clear();
  this.l=this.r=this.ph=this.count=this.pos=this.wet=this.lag=this.glen=this.start=this.env=0;
 }
 config(t,bpm){
  const k=t.fx|0,a=clip(t.a*.01),b=clip(t.b*.01),sr=this.rate;
  if(this.kind!==k){this.clear();this.kind=k}
  this.a=a;this.b=b;this.mix=t.mix*.01;
  this.speed=0;
  switch(k){
   case 1:case 20:this.fb=.49+.479*a;this.coef=k===1?.57:.07+.85*b;break;
   case 2:case 3:case 4:case 17:case 18:case 22:
    this.delay=Math.max(2,Math.round(sr*(k===3?.001+.091*a*a:60/bpm*TIMES[Math.round(12*a)])));
    if(!this.lag)this.lag=this.delay;
    this.speed=(k===17?.48:.29)/sr;
    this.fb=.11+.805*b; break;
   case 5:this.grain=Math.max(48,Math.floor(sr*60/bpm*(.018+.6*(1-a)**2)));break;
   case 6:case 7:this.speed=(.045+6.5*a*a)/sr;break;
   case 8:this.speed=19*360**a/sr;break;
   case 9:{
    const i=Math.min(3,Math.floor(a*4)),f=a*4-i,off=2**((b-.5)*1.75);
    this.g=Math.tan(Math.PI*(Processor.v1[i]*(1-f)+Processor.v1[i+1]*f)*off/sr);
    this.h=Math.tan(Math.PI*(Processor.v2[i]*(1-f)+Processor.v2[i+1]*f)*off/sr);break;}
   case 10:this.size=Math.round(.048*sr);this.speed=(1-Math.pow(2,(a-.5)*4))/this.size;break;
   case 11:this.limit=.51*Math.pow(.045,a);this.coef=1-Math.exp(-1/(sr*(.0001+.072*b*b)));break;
   case 13:this.period=1+Math.round(86*(1-a)**2);this.steps=2**(1+Math.round(b*13));break;
   case 14:this.g=2**((a-.5)*4)-1;this.h=2**((b-.5)*4)-1;break;
   case 15:case 16:this.g=Math.tan(Math.PI*Math.min(.44,34*490**a/sr));break;
  }
 }
 tick(l,r){
  const k=this.kind;
  if(!k){this.l=l;this.r=r;return}
  const a=this.a,b=this.b,sr=this.rate,x=.5*(l+r),z=this.z,L=this.mem[0],R=this.mem[1];
  let p=this.ph+this.speed;if(p>=1)p-=1;else if(p<0)p+=1;this.ph=p;
  let u=l,v=r;
  switch(k){
   case 1:case 20:{
    let sum=0;
    for(let i=0;i<6;i++){
     const line=this.room[i];z[i]+=this.coef*(line.read(line.data.length)-z[i]);sum+=z[i];
    }
    for(let i=0;i<6;i++)this.room[i].push((i%2?-.43:.43)*x+this.fb*(z[i]-sum/3));
    const level=k===1?b*1.1:.88;
    u=(z[0]+z[2]-z[3]-.54*z[5])*level;
    v=(z[1]+z[5]-z[4]-.54*z[2])*level;
    break;}
   case 2:case 3:case 4:case 17:case 22:{
    this.lag+=(this.delay-this.lag)*(k===17?.00032:.003);
    const wob=k===4||k===17?Math.sin(TAU*p)*sr*(k===4?.003:.00063):0;
    let left=frac(L,Math.max(1,this.lag+wob)),right=frac(R,Math.max(1,this.lag-wob));
    if(k===22){
     left=.65*left+.39*frac(R,this.lag*.6667)+.21*frac(L,this.lag*1.333);
     right=.65*right+.39*frac(L,this.lag*.75)-.21*frac(R,this.lag*1.25);
    }
    if(k===17){
     z[0]+=.32*(left-z[0]);z[1]+=.31*(right-z[1]);
     left=fold(z[0]*1.33)*.79;right=fold(z[1]*1.33)*.79;
    }
    if(k===4){L.push(x+this.fb*.5*(left+right));R.push(x+this.fb*.5*(left+right))}
    else{L.push(fold(l+this.fb*right));R.push(fold(r+this.fb*left))}
    u=left*(.57+.56*b);v=right*(.57+.56*b);break;}
   case 5:{
    if(this.count<=0){this.glen=this.grain;this.count=4*this.glen;this.pos=0}
    const gate=Math.min(1,this.pos/45,(this.glen-this.pos)/45);
    const y=L.read(this.glen*5-this.count-this.pos)*gate;
    L.push(x);this.count--;if(++this.pos>=this.glen)this.pos=0;
    u=v=x+(y-x)*b;break;}
   case 6:{
    const lag=sr*(.0011+.011*b),w=.84*lag*Math.sin(TAU*p);
    const l1=frac(L,lag+w),r1=frac(R,lag-w);
    L.push(l-.46*b*l1);R.push(r-.46*b*r1);
    u=.65*l+.84*b*l1;v=.65*r+.84*b*r1;break;}
   case 7:{
    const g=.71+.264*Math.sin(TAU*p);
    let vl=l+.3*b*z[18],vr=r+.3*b*z[19];
    for(let j=0;j<12;j+=2){
     const y=z[j]-g*vl,yy=z[j+1]-g*vr;
     z[j]=vl+g*y;z[j+1]=vr+g*yy;vl=y;vr=yy;
    }
    z[18]=vl;z[19]=vr;u=.68*l+b*.76*vl;v=.68*r+b*.76*vr;break;}
   case 8:{const w=(1-b)+1.4*b*Math.sin(TAU*p);u=l*w;v=r*w;break;}
   case 9:u=v=(this.f[0].run(x,this.g,.15,2)+.68*this.f[1].run(x,this.h,.11,2))*.41;break;
   case 10:{
    const q=(p+.5)%1,w=.5-.5*Math.cos(TAU*p);
    const y=frac(L,p*this.size+2)*w+frac(L,q*this.size+2)*(1-w);
    L.push(x);u=v=x+(y-x)*b;break;}
   case 11:{
    const val=Math.max(Math.abs(l),Math.abs(r));
    this.env+=(val-this.env)*(val>this.env?this.coef:32/sr);
    const w=Math.min(1,Math.pow(this.limit/(this.env+1e-8),.82))*(1+a*1.36);
    u=l*w;v=r*w;break;}
   case 12:u=v=fold(x*(1+40*a*a))*b*1.3;break;
   case 13:if(--this.count<=0){z[0]=Math.round(l*this.steps)/this.steps;z[1]=Math.round(r*this.steps)/this.steps;this.count=this.period}
    u=z[0];v=z[1];break;
   case 14:z[0]+=.031*(l-z[0]);z[1]+=.031*(r-z[1]);z[2]+=.43*(l-z[2]);z[3]+=.43*(r-z[3]);
    u=l+this.g*z[0]+this.h*(l-z[2]);v=r+this.g*z[1]+this.h*(r-z[3]);break;
   case 15:case 16:u=this.f[0].run(l,this.g,1.9-1.76*b,k-15);v=this.f[1].run(r,this.g,1.9-1.76*b,k-15);break;
   case 18:{
    if(this.pos>=this.lag)this.pos=0;
    if(!this.pos)this.lag=Math.min(this.delay,Math.floor(sr*1.5));
    const gate=Math.min(1,this.pos/90,(this.lag-this.pos)/90);
    u=L.read(2*this.pos+1)*gate;v=R.read(2*this.pos+1)*gate;
    this.pos++;L.push(l+v*this.fb);R.push(r+u*this.fb);break;}
   case 19:{
    const bit=dirtSample[(this.pos++)&4095]*b;
    u=fold(l*(1+14*a+bit*19));v=fold(r*(1+14*a-bit*19));break;}
   case 21:{
    z[0]+=.15*(l-z[0]);z[1]+=.15*(r-z[1]);
    const d=1+12*a;
    u=fold(d*(l+(b-.5)*1.8*(l-z[0]))+.15)-fold(.15);
    v=fold(d*(r+(b-.5)*1.8*(r-z[1]))+.15)-fold(.15);
    if(!l&&!r&&!z[0]&&!z[1])u=v=0; break;}
  }
  this.wet+=.014*(this.mix-this.wet);
  this.l=l+(u-l)*this.wet;this.r=r+(v-r)*this.wet;
 }
}
Processor.v1=[775,540,286,496,345];Processor.v2=[1170,1890,2290,810,710];
