const fs=require('node:fs'),vm=require('node:vm'),assert=require('node:assert/strict');
const engine=fs.readFileSync('build/core.js','utf8'),pcm=fs.readFileSync('data/voices.pcm'),idx=require('../data/index.json');
const {makeEngine,configure,sample,bang}=vm.runInThisContext(engine+'\n;({makeEngine,configure,sample,bang})');
let v=makeEngine();
const initial={bank:2,speed:1,head:0,tail:1000,loop:1,run:0,source:0,div:2,bpm:135,color:0,level:52};
configure(v,initial,238,idx[24].offset,48000);bang(v);
for(let k=0;k<48000;k++)sample(v,pcm);
console.log('Web AM phase after one second at 0.01x',v.v.phase);
assert.ok(v.v.phase>=2400 && v.v.phase<=2520);
if(process.argv[2]==='slow') process.exit(0);
const b=fs.readFileSync('build/reference.raw');let n=0;
for(let id=0;id<47;id++)for(let rate of [44100,48000,96000]){
 let s=makeEngine(),p={...initial,bank:id<8?0:id<24?1:2,speed:127,color:73,head:145,tail:720};
 const update=()=>configure(s,p,idx[id].size,idx[id].offset,rate);
 update();bang(s);
 for(let i=0;i<8192;i++){
   if(i===2048){p.speed=300;p.tail=0;update()}
   if(i===4096){p.head=1000;update();bang(s)}
   if(i===6144){p.speed=1;p.color=0;update()}
   const v=Math.trunc(sample(s,pcm)*32767)||0;
   assert.equal(v,b.readInt16LE(n));n+=2;
 }
}
assert.equal(n,b.length);
console.log('PASS bit-for-bit match at int16 for',n/2,'samples including hot window and speed changes');
