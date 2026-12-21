// SPDX-License-Identifier: AGPL-3.0-only
// Extends VT 0.3.1's integer clock, drum models, sampled player, anti-click ramps and filter topology.
const DIDS=[KICK,SNARE,CLOSED,OPEN,SNARE];
const HOLD=new Float32Array([.18,-.71,.82,.39,-.88,-.22,.61,-.03,.96,-.73,.26,-.31,-.93,.77,-.43,.47]);
const discrete={amp:1,filter:1,roll:1,bus:1,mod:1,dest:1,sync:1,reset:1,fx:1};
function saw(p,d){
 let y=2*p-1;
 if(p<d){const x=p/d-1;y+=x*x}else if(p>1-d){const x=(p-1)/d+1;y-=x*x}
 return y;
}
class Part {
 constructor(sr,i){
  this.rate=sr;this.i=i;this.ramp=Math.round(sr*.002);
  this.c=new Clock();this.fx=new Processor(sr);this.t=makeTrack(i);this.lfo=0;
  this.drum=new Drum(1/sr);this.player=new Player();this.filter=new Filter();
  this.settings={first:0,last:1000,fade:1,gain:80,pitch:0};
  this.clear();
 }
 clear(){
  this.c.next=this.c.rollStart=0;this.c.odd=false;this.c.local=-1;this.c.rollAt=Infinity;
  this.fx.clear();this.filter.clear();this.drum.clear();this.player.clear();
  this.lfo=this.ph=this.ph2=this.inc=this.env=this.vel=this.press=this.amp=this.sustain=this.level=this.damp=this.out=this.age=this.pan=this.held=this.lastBus=this.glide=0;
  this.until=-1;this.slide=false;this.target=0;this.hitAt=-1;this.trig=-1;this.live=false;
 }
 setup(d){
  const t=this.t;
  let m=this.lfo-Math.floor(this.lfo);
  const dur=t.sync?MODTIME[Math.round(t.speed*.18)]*60/d.s.bpm:1/(.035*Math.pow(850,t.speed/100));
  this.speed=1/(dur*this.rate);
  switch(t.mod){
   case 0:m=1-2*m;break;
   case 1:m=m<.5?1:-1;break;
   case 2:m=1-4*Math.abs(m-.5);break;
   case 3:m=HOLD[Math.floor(this.lfo+this.held)&15];break;
   case 4:m=this.trig<0?0:Math.exp(-5*(d.frame-this.trig)*this.speed);break;
  }
  m*=t.depth*.01;
  const i=this.i,k=t.dest;
  this.pitch=clip(t.pitch+(k===0?m*12:0),-40,40);
  this.tune=Math.pow(2,this.pitch/12);
  this.drum.dt=this.tune/this.rate;
  if(this.player.pcm)this.player.step=this.nativeStep*this.tune;
  this.pan=clip(t.pan*.02+(k===2?m:0),-1,1);
  this.pl=Math.sqrt(1-this.pan);this.pr=Math.sqrt(1+this.pan);
  const cut=t.cut+(k===3?m*52:0)+(i===6?(d.s.macros[0]-50)*.86:i===7?(d.s.macros[0]-50)*.34:0);
  const hz=38*Math.pow(480,clip(.01*(cut+t.env*this.env*(this.press?1.19:1))));
  this.g=Math.tan(Math.PI*Math.min(this.rate*.425,hz)/this.rate);
  this.q=1.72-1.602*clip(t.res*.01+(k===6?m:0));
  this.morph=clip(t.shape*.01+(k===4?m:0));
  this.col=clip(t.color*.01+(k===5?m:0));
  this.dr=clip(t.drive*.01+(k===7?m:0)+((i===0||i===5)?(d.s.macros[1]-50)*.009:0));
  this.send=clip(t.send*.01+(k===10?m:0));
  if(k===8||k===9){t.a=clip(this.rawA+(k===8?m*100:0),0,100);t.b=clip(this.rawB+(k===9?m*100:0),0,100)}
  this.fx.config(t,d.s.bpm);
  this.fall=Math.exp(-1/(this.rate*(.014+.45*(t.decay*.01)**2)));
  this.slope=Math.exp(-1/(this.rate*(.026+.7*(t.decay*.01)**2)));
  this.grip=1-Math.exp(-1/(this.rate*(.00035+.13*(t.glide*.01)**2*156/d.s.bpm)));
  this.target= d.s.mute[i]||d.solo&&!(d.solo&(1<<i))||d.breakOn&&(i===0||i===5) ? 0:
    t.level*.01*clip(1+(k===1?m:0),0,1.9);
  this.duck=t.duck*.01;
 }
 fire(d,row,j,tick,width,roll=false){
  const i=this.i,c=this.c,t=this.t,note=row.note[j];
  this.press=row.hit[j]===2;this.vel=(1+(this.press?.49:-.26)*t.accent*.01)*(roll?.82:1);
  this.trig=d.frame;
  const joined=i>=5&&(this.slide||this.until>tick)&&!roll&&this.live&&this.amp>.02&&c.rollCount===1;
  this.incTarget=440*Math.pow(2,(note-69)/12)/this.rate;
  if(!joined||!t.glide)this.inc=this.incTarget;
  this.slide=!!row.slide[j]&&c.rollCount===1;
  this.until=tick+width*(this.slide?1.01:.01*row.gate[j]);
  this.live=true;this.age=0;
  if(!joined){
   this.env=1;
   if(t.reset){this.lfo=0;this.held=(this.held+1)&15}
   if(this.amp<.005)this.ph=this.ph2=0;
  }else if(this.press)this.env=Math.max(this.env,.66);
  this.setup(d);
  if(i<5){
   this.sustain=1;
   this.drum.cut(this.ramp);this.player.cut(this.ramp);
   const v=t.source===13?d.samples[i]:factory[t.source];
   if(v){this.settings.pitch=this.pitch;this.nativeStep=v.rate/this.rate;this.player.start(v,this.vel,this.settings,this.rate)}
   else this.drum.hit(DIDS[i],this.vel,this.ramp);
   if(i===0&&this.target>0)d.pump=1;
   if(i===2||i===3)d.parts[5-i].choke(d);
  }
  this.hitAt=d.frame;
 }
 choke(d){this.live=false;this.until=-1;this.slide=false;this.drum.cut(this.ramp);this.player.cut(this.ramp);this.c.rollAt=Infinity}
 audio(d){
  const t=this.t,i=this.i;
  this.level+=.015*(this.target-this.level);
  this.lfo+=this.speed;this.env*=this.fall;
  let x=0;
  if(i<5){
   if(t.amp&&d.phase>=this.until)this.sustain*=.979;
   else if(!t.amp)this.sustain*=this.slope;
   x=(this.drum.tick(1,this.ramp,this.morph*1.35)+this.player.tick(this.ramp))*this.sustain;
   if(i===0)x*=1.44;
   if(i===2||i===3)x*=1.25;
   if(i===1)x*=1.12;
  }else{
   if(d.phase>=this.until){this.live=false;this.slide=false}
   this.amp+=(this.live?((t.amp?1:this.env*.74+.26)*this.vel-this.amp)*.023:-this.amp*.008);
   if(this.amp>1e-6){
    this.inc+=this.grip*(this.incTarget-this.inc);
    const step=clip(this.inc*this.tune,.00001,.42);
    const a=saw(this.ph,step),p=this.ph+.27+this.col*.41;
    const pulse=a-saw(p>=1?p-1:p,step);
    const step2=step*(.5+.007*this.col);
    let voice=a*(1-this.morph)+pulse*this.morph*.81;
    const sub=Math.sin(TAU*this.ph2);
    voice+=this.col*(i===5?sub:.48*saw(this.ph2,step2));
    this.ph+=step;if(this.ph>=1)this.ph-=1;
    this.ph2+=step2;if(this.ph2>=1)this.ph2-=1;
    x=voice*this.amp*(i===5?.78:.57);
   }
  }
  let y=this.filter.run(x,this.g,this.q,t.filter);
  if(this.dr>0)y=fold(y*(1+6*this.dr))/(1+1.33*this.dr);
  if(i===5||i===0)y*=1+(d.s.macros[1]-50)*.003;
  y*=this.level*(1-this.duck*d.pump);
  this.fx.tick(y*this.pl,y*this.pr);
  this.out=Math.max(Math.abs(this.fx.l),this.out*.99955);
 }
}
class Deck {
 constructor(rate,s){
  this.rate=rate;this.span=150*rate;
  if(!factory)factory=buildFactory();
  this.parts=PARTS.map((_,i)=>new Part(rate,i));this.fx=[new Processor(rate),new Processor(rate),new Processor(rate)];
  this.bt=s.buses.map(t=>({...t}));this.bus=new Float64Array(6);
  this.samples=Array(8).fill(null);this.echo=new Processor(rate);this.echoSetup={fx:17,a:58,b:74,mix:100};
  this.lanes=Array.from({length:24},()=>({value:0,valid:false}));
  this.s=s;this.chain=false;this.solo=0;this.slot=s.slot;
  this.dRelease=Math.exp(-1/(.066*rate));this.dcRate=1-Math.exp(-TAU*15/rate);
  this.stop();
 }
 update(s){
  const old=this.s;this.s=s;
  for(let i=0;i<8;i++)if(old.tracks[i].source!==s.tracks[i].source)this.parts[i].choke(this);
  this.apply();
 }
 apply(){
  for(let i=0;i<8;i++){
   const p=this.parts[i];Object.assign(p.t,this.s.tracks[i]);
   p.rawA=p.t.a;p.rawB=p.t.b;
  }
  for(let i=0;i<3;i++)Object.assign(this.bt[i],this.s.buses[i]);
  for(let i=0;i<24;i++)this.lanes[i].valid=false;
  this.scene=this.s.scenes[this.slot];this.refresh(true);
 }
 stop(){
  this.playing=false;this.breakOn=false;this.returning=false;this.roll=false;this.throwOn=false;
  this.phase=this.frame=this.first=this.next=this.nextMaster=this.pump=this.dcL=this.dcR=this.wash=this.loL=this.loR=this.peak=this.block=this.energy=0;
  this.global=-1;this.pending=-1;this.bar=0;this.local=0;this.fault=false;
  for(let i=0;i<8;i++)this.parts[i].clear();
  for(let i=0;i<3;i++)this.fx[i].clear();
  this.echo.clear();this.apply();
 }
 play(){if(!this.playing){this.stop();this.playing=true}}
 cue(n){
  if(n<0||n>7||n===this.slot)this.pending=-1;
  else if(this.playing)this.pending=n;
  else {this.slot=n;this.apply()}
 }
 low(){if(this.breakOn)this.returning=!this.returning;else this.breakOn=true;this.refresh(false)}
 select(n,at){
  this.slot=n;this.pending=-1;this.first=this.global;
  for(let i=0;i<8;i++){const c=this.parts[i].c;c.next=at;c.odd=false;c.local=-1;c.rollAt=Infinity}
  this.apply();
 }
 refresh(reset=false){
  const list=this.scene.lanes;
  const time=Math.max(0,this.phase/this.span-this.first);
  for(let i=0;i<list.length;i++){
   const m=list[i],a=m.values,n=a.length,idx=Math.floor(time)%n,p=m.track<8?this.parts[m.track]:null;
   const obj=p?p.t:this.bt[m.track-8],k=m.key,hold=!!(p&&(m.mode||discrete[k]));
   let x=a[idx];
   if(x===null){for(let j=1;j<n;j++){x=a[(idx-j+n)%n];if(x!==null)break}}
   if(x===null)continue;
   if(hold){
    const c=this.lanes[i];
    if(!c.valid||this.hitTrack===m.track||reset){c.value=x;c.valid=true}
    x=c.value;
   }else if(a[(idx+1)%n]!=null)x+=(time-Math.floor(time))*(a[(idx+1)%n]-x);
   obj[k]=x;
   if(p&&k==='a')p.rawA=x;
   if(p&&k==='b')p.rawB=x;
  }
  for(let i=0;i<8;i++)this.parts[i].setup(this);
  for(let i=0;i<3;i++)this.fx[i].config(this.bt[i],this.s.bpm);
  this.echo.config(this.echoSetup,this.s.bpm);
 }
 events(){
  if(this.phase>=this.nextMaster){
   this.global++;this.bar=Math.floor(this.global/16);
   if(!(this.global%16)){
    if(this.returning)this.breakOn=this.returning=false;
    if(this.pending!==-1)this.select(this.pending,this.nextMaster);
    else if(this.chain&&this.global-this.first>=16*this.scene.bars)this.select((this.slot+1)%8,this.nextMaster);
   }
   this.local=this.global-this.first;
   this.nextMaster+=this.span;this.refresh();
  }
  let next=this.nextMaster;
  for(let i=0;i<8;i++){
   const part=this.parts[i],c=part.c,row=this.scene.rows[i];
   if(this.phase>=c.next){
    const at=c.next,j=c.local=(c.local+1)%row.len;
    const swing=row.div>2?0:(this.s.swing-50)/50;
    c.width=Math.round(this.span/6*SIXTHS[row.div]*(1+(c.odd?-swing:swing)));c.odd=!c.odd;
    c.next+=c.width;c.rollAt=Infinity;
    if(row.hit[j]||this.roll&&i===1){
     this.hitTrack=i;
     const list=this.scene.lanes;
     for(let q=0;q<list.length;q++){
      const m=list[q];if(m.track!==i||!(m.mode||discrete[m.key]))continue;
      const x=m.values[this.local%m.values.length];if(x!=null){this.lanes[q].value=x;part.t[m.key]=x;if(m.key==='a')part.rawA=x;if(m.key==='b')part.rawB=x}
     }
     this.hitTrack=-1;
     c.rollStart=at;c.rollIndex=0;
     c.rollCount=this.roll&&i===1?2:Math.max(row.rep[j],part.t.roll);
     if(!(i===3&&this.parts[2].hitAt===this.frame))part.fire(this,row,j,at,c.width/c.rollCount);
     c.advanceRoll();
    }
   }else if(this.phase>=c.rollAt){
    part.fire(this,row,c.local,c.rollAt,c.width/c.rollCount,true);c.advanceRoll();
   }
   next=Math.min(next,c.next,c.rollAt);
  }
  this.next=next;
 }
 render(left,right){
  if(!this.playing||this.fault){left.fill(0);right.fill(0);return}
  const bus=this.bus,s=this.s;
  for(let f=0;f<left.length;f++){
   if(this.phase>=this.next)this.events();
   if(!(this.frame%64))this.refresh();
   let l=0,r=0;
   bus.fill(0);
   for(let i=0;i<8;i++){
    const p=this.parts[i];p.audio(this);
    const q=p.t.bus-1,x=p.fx.l,y=p.fx.r,d=q<0?0:p.send;
    if(d){bus[2*q]+=x*d;bus[2*q+1]+=y*d}
    l+=x*(1-d);r+=y*(1-d);
   }
   for(let j=0;j<3;j++){
    const fx=this.fx[j];fx.tick(bus[2*j],bus[2*j+1]);
    if(j<2&&(s.path&(1<<j))){bus[2*j+2]+=fx.l;bus[2*j+3]+=fx.r}
    else{l+=fx.l;r+=fx.r}
   }
   this.wash+=.0025*(s.macros[2]*.01-this.wash);
   this.loL+=.04*(l-this.loL);this.loR+=.04*(r-this.loR);
   const send=this.throwOn?.83:this.wash*.73;
   this.echo.tick(send*(l-this.loL),send*(r-this.loR));
   l=l-this.loL*this.wash+.81*this.echo.l;r=r-this.loR*this.wash+.81*this.echo.r;
   this.dcL+=this.dcRate*(l-this.dcL);this.dcR+=this.dcRate*(r-this.dcR);
   this.energy+=.006*(s.vol*.0107-this.energy);
   const u=fold(1.09*(l-this.dcL))*.88*this.energy,v=fold(1.09*(r-this.dcR))*.88*this.energy;
   if(!Number.isFinite(u+v)){this.fault=true;left.fill(0,f);right.fill(0,f);return}
   left[f]=u;right[f]=v;this.peak=Math.max(this.peak,Math.abs(u),Math.abs(v));
   this.frame++;this.phase+=10*s.bpm;this.pump*=this.dRelease;
  }
 }
 state(){
  const peak=this.peak;this.peak=0;
  return {playing:this.playing,slot:this.slot,pending:this.pending,step:this.global,local:this.local,bar:this.bar,peak,
   pos:this.parts.map(p=>p.c.local),levels:this.parts.map(p=>p.out),breakOn:this.breakOn,returning:this.returning,fault:this.fault};
 }
}
