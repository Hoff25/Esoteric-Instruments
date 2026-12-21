// SPDX-License-Identifier: AGPL-3.0-only
// Polling drains the stereo recording ring outside process(). Silence the device on an unrecoverable fault.
class RiftStage extends AudioWorkletProcessor{
 constructor(options){
  super();this.d=new Rift.Deck(sampleRate,options.processorOptions.set);
  this.cap=sampleRate*18;this.l=new Float32Array(this.cap);this.r=this.l.slice();
  this.read=this.wrote=0;this.capture=this.overflow=false;
  this.port.onmessage=e=>{
   const m=e.data,d=this.d;
   try{switch(m.op){
    case 'play': d.play();break;
    case 'stop': d.stop();this.drain(true);break;
    case 'cue': d.cue(m.n);break;
    case 'low': d.low();break;
    case 'state': this.drain(false);this.port.postMessage({state:d.state()});break;
    case 'startRec': this.read=this.wrote=0;this.capture=true;this.overflow=false;break;
    case 'endRec': this.drain(true);break;
    case 'sample': d.samples[m.i]=m.asset;d.parts[m.i].choke(d);break;
    case 'set':d.update(m.s);break;
    case 'edit':{
     if(m.i<0)d.s[m.k]=m.v;
     else if(m.i<8)d.s.tracks[m.i][m.k]=m.v;
     else d.s.buses[m.i-8][m.k]=m.v;
     d.apply();break;}
    case 'move':d.s.macros[m.i]=m.v;break;
    case 'motion':d.s.scenes[m.slot].lanes=m.lanes;d.apply();break;
    case 'stage': d.chain=m.chain;d.solo=m.solo;d.roll=m.roll;d.throwOn=m.echo;d.refresh();break;
    case 'load':d.stop();d.chain=false;d.solo=0;d.slot=m.s.slot;d.samples=m.samples;d.update(m.s);break;
   }}catch(e){this.port.postMessage({error:e.message})}
  };
 }
 drain(done){
  if(!this.capture)return;
  done=done||this.overflow;
  if(!done&&this.wrote-this.read<8192)return;
  const n=this.wrote-this.read,l=new Float32Array(n),r=new Float32Array(n);
  for(let i=0;i<n;i++){const j=this.read++%this.cap;l[i]=this.l[j];r[i]=this.r[j]}
  this.port.postMessage({chunk:true,l,r,done,overflow:this.overflow},[l.buffer,r.buffer]);
  if(done)this.capture=false;
 }
 process(inputs,outputs){
  const l=outputs[0][0],r=outputs[0][1];this.d.render(l,r);
  if(this.capture&&this.d.playing&&!this.overflow){
   if(this.wrote+l.length-this.read>this.cap)this.overflow=true;
   else for(let j=0;j<l.length;j++){const k=(this.wrote++)%this.cap;this.l[k]=l[j];this.r[k]=r[j]}
  }
  return true;
 }
}
registerProcessor('rift-stage',RiftStage);
