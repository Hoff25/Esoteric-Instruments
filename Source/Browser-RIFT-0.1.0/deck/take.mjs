// SPDX-License-Identifier: AGPL-3.0-only
import fs from 'node:fs';
import vm from 'node:vm';
import {performance} from 'node:perf_hooks';
await import('../out/rift-engine.js');
const {wav}=vm.runInThisContext(fs.readFileSync('web/dist/session.js','utf8')+'\nVTSessions');
const rate=48000;
for(const i of [0,1,2]){
 const s=Rift.checkSet(Rift.makeSet(i)),engine=new Rift.Deck(rate,s);
 const frames=rate*240/s.bpm,n=Math.ceil(32*frames),l=new Float32Array(n),r=l.slice();
 const timer=performance.now();
 engine.chain=true;engine.play();
 for(let j=0;j<n;j+=512){
  const pos=j/frames,bar=Math.floor(pos),phase=pos-bar;
  const wind=pos>=12&&pos<16||pos>=24&&pos<28;
  const ramp=(pos%4)/4;
  s.macros[0]=Math.round(34+22*ramp+7*Math.sin(pos*1.6)+(wind?14*ramp:0));
  s.macros[1]=Math.round(44+(bar>=16?16:4)+7*ramp);
  s.macros[2]=wind?Math.round(32+66*ramp):0;
  engine.throwOn=[7,11,15,23,27].includes(bar)&&phase>.65;
  engine.roll=[7,15,21,31].includes(bar)&&phase>(bar===15?.45:.76);
  if(pos>=9.5&&pos<10&&!engine.breakOn){engine.low();engine.low()}
  if(pos>=21.75&&pos<22&&!engine.breakOn){engine.low();engine.low()}
  engine.render(l.subarray(j,j+512),r.subarray(j,j+512));
 }
 if(engine.fault)throw Error('Nonfinite');
 const fade=Math.floor(rate*.025);for(let j=0;j<fade;j++){l[n-j-1]*=j/fade;r[n-j-1]*=j/fade}
 fs.writeFileSync('out/take-'+i+'.wav',wav(l,r,rate));
 console.log(i,s.name,s.bpm,'seconds',n/rate,'peak',engine.peak,'render ms',performance.now()-timer);
}
