const fs=require('node:fs'),z=require('node:zlib'),assert=require('node:assert/strict');
const reference=require('node:child_process').execFileSync('build/meters.exe',{encoding:'utf8'}).trim().split(/\r?\n/).map(x=>x.split(' ').map(Number));
const page=fs.readFileSync(process.argv[2]||'../Mutantalist-0.4.0.html','utf8');
function bytes(key){return z.gunzipSync(Buffer.from(page.split(key+":'")[1].split("'")[0],'base64'))}
function wasm(key){
 const stub=()=>8;
 const a=new WebAssembly.Instance(new WebAssembly.Module(bytes(key)),{wasi_snapshot_preview1:{fd_close:stub,fd_write:stub,fd_seek:stub},canvas:{rect:stub,stroke:stub,text:stub,dot:stub}}).exports;
 a._initialize();return a;
}
const ui=wasm('ui'),processor=wasm('dsp'),bank=bytes('bank');
const ptr=ui.reserve(bank.length);
new Uint8Array(ui.memory.buffer,ptr,bank.length).set(bank);assert(ui.load(1));
const offset=Number(page.match(/pcmOffset:(\d+)/)[1]);
const mem=processor.memory.buffer;
new Uint8Array(mem,processor.bankBuffer(),96000*96).set(bank.subarray(offset,offset+96000*96));
processor.init(739313);
const l=new Float32Array(mem,processor.leftBuffer(),128),r=new Float32Array(mem,processor.rightBuffer(),128);
let worst=0;
for(let i=0;i<12;i++){
 const a=ui.press(180+i);assert.equal(a,120);
 new Uint8Array(mem,processor.packet(),ui.patchLen()).set(new Uint8Array(ui.memory.buffer,ui.patch(),ui.patchLen()));
 processor.send(a,0,i+1);
 let left=0,right=0,delta=0;
 for(let k=0;k<48000;k+=128){
    processor.audio(128,0);
    for(let j=0;j<128;j++){left+=l[j]**2;right+=r[j]**2;delta+=Math.abs(l[j]-r[j]);}
 }
 const values=[Math.sqrt(left/48000),Math.sqrt(right/48000),delta/48000];
 for(let j=0;j<3;j++)worst=Math.max(worst,Math.abs(reference[i][j+1]-values[j]));
 assert(values[0]>.0001&&values[1]>.0001);
}
console.log('Native vs embedded WASM, 12 x 48000 frames, maximum stereo RMS or mean side difference',worst);
assert(worst<.00001);
console.log('PASS per-study web and native meters');
