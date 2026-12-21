// SPDX-License-Identifier: AGPL-3.0-only
import fs from 'node:fs'; import vm from 'node:vm'; import assert from 'node:assert/strict';
const root=new URL('../dist/index.html',import.meta.url),native=process.argv[2];
const html=fs.readFileSync(root,'utf8');
const read=id=>html.split('<script id="vt-'+id+'"')[1].split('>\n').slice(1).join('>\n').split('</script>')[0];
for(let id of ['app','engine','session','worklet','fill','export'])new vm.Script(read(id));
let self=globalThis.self=globalThis;
for(const f of ['engine','session','export','fill'])vm.runInThisContext(read(f),{filename:f});
const S=vm.runInThisContext('VTSessions'), F=vm.runInThisContext('VTFill'), Core=globalThis.VTProcessorCore;
const params=kind=>({session:S.preset(0),bank:Array(32).fill(null),kind,bars:2,tail:false});
let a=Buffer.from(bounce(params('mix')));assert.equal(a.length,921644);
let max=0,xx=0,yy=0,xy=0,ee=0;
if(native){
 const b=fs.readFileSync(native+'/Clean.wav');assert.equal(a.length,b.length);
 for(let i=44;i<a.length;i+=3){const x=a.readIntLE(i,3),y=b.readIntLE(i,3);xx+=x*x;yy+=y*y;xy+=x*y;max=Math.max(max,Math.abs(x-y));ee+=(x-y)**2}
 const similarity=xy/Math.sqrt(xx*yy);assert.ok(max<=8,'Windows export agreement');console.log('After 16 two bars, both stereo channels vs Windows Clean.wav: correlation',similarity,'web/native dB',10*Math.log10(xx/yy),'error dB rel',10*Math.log10(ee/yy),'peak absolute delta',max/8388608);
}
for (const [k,c] of [['kit',9],['stems',6]]){
 const z=Buffer.from(bounce(params(k)));assert.equal(z.readUInt16LE(z.length-12),c);let i=0;
 for(let j=0;j<c;j++){
   assert.equal(z.readUInt32LE(i),0x04034b50);
   const length=z.readUInt32LE(i+18),n=z.readUInt16LE(i+26);
   const name=z.toString('utf8',i+30,i+30+n);
   if(name.endsWith('.wav'))assert.ok(z.subarray(i+30+n+44,i+30+n+length).some(Boolean)||name.includes('S2')||name.includes('Open'),name);
   i+=30+n+length;
 }
 console.log(k,c,'entries',z.length)
}
const {session:s,bank}=params('mix');const p=s.patterns[0], e=new Core(48000).load(s,bank);
const data=F.make(p,{part:5,source:3,mode:3,last:15,first:0,from:0,to:15,gen:true,seed:55});assert(data.ok);
const run=n=>{e.render(new Float32Array(n),new Float32Array(n));return e.status()};
e.start();run(100);
e.audition(5,data.row);assert(run(76800).auditionPlaying);assert.equal(run(76800).audition,-1);
for(let i=0;i<4;i++)assert(e.overlay(5,data.row,3+i,4+i));
const orig=S.encode(s,bank);run(76800*5);assert.deepEqual(orig,S.encode(s,bank));assert.equal(e.status().bar,7);assert(!e.status().fault);
console.log('PASS audition, four temporary bars, immutable session and export formats');
