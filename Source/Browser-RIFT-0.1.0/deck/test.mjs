// SPDX-License-Identifier: AGPL-3.0-only
import fs from 'node:fs';import vm from 'node:vm';import assert from 'node:assert/strict';import {createHash} from 'node:crypto';
const html=fs.readFileSync('out/Rift-0.1.0.html','utf8');
console.log('HTML sha256',createHash('sha256').update(html).digest('hex'));
const script=id=>html.split('<script id="'+id+'"')[1].split('>\n').slice(1).join('>\n').split('</script>')[0];
for(const n of ['engine','panel','io','audio','worker'])new vm.Script(script(n));
vm.runInThisContext(script('engine'));
const {makeSet,checkSet,FX,Processor,Deck}=Rift;
const work=(d,n)=>{const a=new Float32Array(n),b=a.slice();d.render(a,b);assert(!d.fault);return a};
const energy=a=>a.reduce((s,x)=>s+x*x,0)/a.length;
const dig=a=>createHash('sha256').update(a).digest('hex');
let fails=0;
function test(name,fn){try{fn();console.log('PASS',name)}catch(e){++fails;console.log('FAIL',name,e.stack)}}
test('preset serialization, bounded schema, blank, broken set rejected',()=>{
 for(let i=0;i<4;i++){const s=makeSet(i);assert.deepEqual(checkSet(JSON.parse(JSON.stringify(s))),s)}
 const b=makeSet(3);const d=new Deck(48000,b);d.play();assert.equal(energy(work(d,48000)),0);b.scenes[0].rows[2].len=0;assert.throws(()=>checkSet(b));
});
test('22 active algorithms with distinct output, pitch, dynamics, delay, finite tails and clean reset',()=>{
 const fx=new Processor(48000),seen=new Set();
 for(let i=1;i<FX.length;i++){
  const out=new Float32Array(51000);fx.config({fx:i,a:54,b:76,mix:98},156);
  for(let n=0;n<out.length;n++){const x=n<17600?.3*Math.sin(n*.052)+.19*Math.sin(n*.13):0;fx.tick(x,-.25*x);out[n]=fx.l;assert(Number.isFinite(fx.r+fx.l))}
  assert(energy(out)>1e-8,FX[i][0]);seen.add(dig(out));fx.clear();fx.tick(0,0);assert.equal(fx.l,0,FX[i][0]);
 }assert.equal(seen.size,22);
});
test('overdrive emits digital silence after a hit dies out',()=>{
 const p=new Processor(44100);p.config({fx:21,a:40,b:60,mix:100},150);p.tick(1,.5);for(let n=0;n<28000;n++)p.tick(0,0);assert(Math.abs(p.l)<1e-9,'residual '+p.l)
});
test('24 motion lanes and all sync/free LFO modes',()=>{
 const s=makeSet(),sc=s.scenes[0];sc.lanes=[];for(let i=0;i<8;i++)for(const key of ['cut','pan','drive'])sc.lanes.push({track:i,key,mode:0,values:[0,40,0,40]});
 checkSet(s);const d=new Deck(44100,s);d.play();work(d,2000);assert(d.parts.every(p=>p.t.cut>0&&p.t.cut<40));
 sc.lanes=[];let hashes=new Set();for(let mod=0;mod<5;mod++)for(let sync=0;sync<2;sync++){Object.assign(s.tracks[6],{mod,sync,depth:83,speed:41,dest:3});d.stop();d.play();hashes.add(dig(work(d,79380)))}
 assert.equal(hashes.size,10)
});
test('scheduled return, scene queue, 15-step phase and silent stop at both sample rates',()=>{
 for(const rate of [44100,48000]){
  const s=makeSet();s.bpm=150;s.scenes[0].rows[6].len=15;
  const d=new Deck(rate,s),bar=rate*1.6;d.play();work(d,8192);d.low();assert.equal(d.parts[0].target,0);assert.equal(d.parts[5].target,0);assert(d.parts[6].target>0);
  d.low();work(d,bar-8192);assert(d.breakOn);work(d,1);assert(!d.breakOn&&d.parts[0].target>0);assert.equal(d.parts[6].c.local,1);
  d.cue(4);work(d,bar-1);assert.equal(d.slot,0);work(d,1);assert.equal(d.slot,4);assert.equal(d.parts[0].hitAt,bar*2);
  d.stop();assert.equal(energy(work(d,512)),0);
 }
});
test('repeatable 128 / 257 frame blocks, score unchanged, distinct serial vs parallel FX',()=>{
 const s=makeSet(),d=new Deck(48000,s),pre=JSON.stringify(s);
 const render=n=>{d.stop();d.play();const a=new Float32Array(90000);for(let i=0;i<a.length;i+=n){let x=a.subarray(i,i+n);d.render(x,new Float32Array(x.length))}return dig(a)};
 const h=render(128);assert.equal(h,render(257));assert.equal(JSON.stringify(s),pre);s.path=3;assert.notEqual(h,render(128))
});
test('audio worklet live recording and standalone WAV worker',()=>{
 let proc;const messages=[];
 const context=vm.createContext({sampleRate:48000,AudioWorkletProcessor:class{constructor(){this.port={postMessage:m=>messages.push(m)}}},registerProcessor:(name,p)=>proc=p});
 vm.runInContext(script('engine')+'\n'+script('audio'),context);const a=new proc({processorOptions:{set:makeSet()}});
 const send=op=>a.port.onmessage({data:{op}});send('startRec');send('play');for(let i=0;i<70;i++)a.process([],[[new Float32Array(128),new Float32Array(128)]]);send('state');send('stop');
 const x=messages.filter(m=>m.chunk);assert.equal(x.length,2);assert(x.at(-1).done);assert(energy(x[0].l)>0);
 const ctx=vm.createContext({TextEncoder,TextDecoder,postMessage:m=>messages.push(m),onmessage:null});
 vm.runInContext(script('engine')+'\n'+script('io')+'\n'+script('worker'),ctx);
 ctx.onmessage({data:{live:x,count:70*128,rate:48000}});assert.equal(messages.at(-1).file.length,44+70*128*6);
 ctx.onmessage({data:{s:makeSet(),sample:true,samples:Array(8).fill(null),solo:1}});
 assert(energy(messages.at(-1).pcm)>0)
});
if(fails)process.exitCode=1;
