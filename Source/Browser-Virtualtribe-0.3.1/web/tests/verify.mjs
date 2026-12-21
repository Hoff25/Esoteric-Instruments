// SPDX-License-Identifier: AGPL-3.0-only
import fs from 'node:fs'; import vm from 'node:vm'; import assert from 'node:assert/strict';
const root=new URL('../dist/',import.meta.url),native=process.argv[2];
const file=f=>fs.readFileSync(new URL(f,root),'utf8');
for(const f of ['engine.js','fill.js','session.js'])vm.runInThisContext(file(f),{filename:f});
const S=vm.runInThisContext('VTSessions'), F=vm.runInThisContext('VTFill'), Core=globalThis.VTProcessorCore;
for(let i=0;i<4;i++){
 let s=S.preset(i),bytes=S.encode(s);assert.equal(bytes.byteLength,9812);assert.deepEqual(S.decode(bytes).session,s);
 let c=bytes.slice();c[100]^=1; assert.throws(()=>S.decode(c));
 if(native){
   let name=['After-16','Response','Night-Relay','Blank'][i];
   let gold=fs.readFileSync(native+'/'+name+'.emxstudy'), decoded=S.decode(gold);
   assert.deepEqual(S.encode(decoded.session,decoded.bank),new Uint8Array(gold));
   console.log(name,'native v3 round trip exact, matches built-in:',gold.equals(bytes));
   if(!gold.equals(bytes))console.log('differing byte indices',Array.from(gold.keys()).filter(k=>gold[k]!==bytes[k]).slice(0,20));
 }
}
if(native)for(let f of ['Portable','Drop']){
 let b=fs.readFileSync(native+'/'+f+'.emxstudy'),x=S.decode(b);
 assert.deepEqual(S.encode(x.session,x.bank),new Uint8Array(b));console.log(f,'native import roundtrip',b.byteLength);
}
let s=S.preset(0),p=s.patterns[0], bank=new Array(32).fill(null), e=new Core(48000).load(s,bank);
const run=(n,core=e)=>{let l=new Float32Array(n),r=new Float32Array(n);core.render(l,r);assert(!core.status().fault);for(let i=0;i<n;++i)if(!(Math.abs(l[i])<1&&Math.abs(r[i])<1))throw Error('output');return l};
let rms=a=>Math.sqrt(a.reduce((n,x)=>n+x*x,0)/a.length);assert.equal(rms(run(512)),0);
e.start();let a=run(76800);assert(rms(a)>.002);console.log('One bar RMS',rms(a),'clock',e.status().local.join(','));assert.equal(e.status().step,15);assert.equal(e.status().local[2],0);e.queue(1);run(16);assert.equal(e.status().slot,1);e.stop();assert.equal(rms(run(512).slice(256)),0);
e.load(s,bank); e.start();let small=new Float32Array(76800);for(let j=0;j<600;j++)small.set(run(128),128*j);assert.deepEqual(small,a);
for(let mode=0;mode<4;mode++){
 let req={part:mode===3?5:3,source:3,mode,first:0,last:7,from:mode===3?0:8,to:15,replace:true,count:3,low:36,high:64,seed:23,gen:true,spacing:2,variation:0,landing:0};
 let z=F.make(p,req);assert(z.ok,z.message);assert.deepEqual(F.make(p,req),z);assert.equal(F.make(p,{...req,gen:false}).ok,mode===0);
 console.log('fill',mode,z.row.hit.slice(0,16).join(''));
 if(mode===3){assert.equal(z.row.hit[14],p.steps[5][14]);assert.equal(z.row.hit[15],p.steps[5][15]);assert(z.row.hit.some(Boolean))}
}
let t=structuredClone(s);t.patterns[0].length[2]=19;e.update(t); e.land();run(76800+20);assert.equal(e.status().activeLength[2],19);
e.stop();e.preview(0);assert(rms(run(9600))>.001);
let w=S.wav(a,a,48000);bank[0]=S.importWav(w,'test.wav');s.patterns[0].sound[0].source=13;let decoded=S.decode(S.encode(s,bank));assert.deepEqual(decoded.bank[0].pcm,bank[0].pcm);
for(let rate of [44100,48000,96000]){
 let c=new Core(rate).load(decoded.session,decoded.bank);c.start();assert(rms(run(rate,c))>.001);c.tail();run(2*rate,c);assert(rms(run(256,c))<.00001);
}
console.log('PASS native sessions, sampler, clock, fills, block independence, tails and timing');
