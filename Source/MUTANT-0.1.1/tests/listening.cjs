// Compare the actual embedded DSP and panel on both sides of the listening changes.
const fs=require('node:fs'),vm=require('node:vm'),crypto=require('node:crypto');
const before=process.argv.includes('--before');
const root=before?'2026-12-21':'2026-12-21-WT-AM';
const file='playtests/'+root+'/Mutant.html';
const html=fs.readFileSync(file,'utf8');
const pure=html.split('<script>')[1].split('let context,node,scope')[0];
const env={atob,document:{querySelector(){return {getContext(){}}}}};
vm.runInNewContext(pure+'\nthis.api={p,defaults,tables,pcm,makeEngine,configure,sample,bang,silence,slot,setVal,choose,valueName}',env);
const {p,defaults,tables,pcm,makeEngine,configure,sample,bang,silence,slot,setVal,choose,valueName}=env.api;
const hash=crypto.createHash('sha256');
for(let i=0;i<23;i++){
  const t=tables[(before?24:0)+i];
  hash.update(pcm.slice(t.offset,t.offset+t.size));
  for(let rate of [44100,48000,96000]) for(let speed of [1,50,75,100,150]){
    const s=makeEngine(),v={...defaults,bank:2,speed:before?speed:speed*10,loop:1,color:61};
    configure(s,v,t.size,t.offset,rate);bang(s);
    const b=Buffer.alloc(4096);
    for(let k=0;k<2048;k++) b.writeInt16LE(Math.trunc(sample(s,pcm)*32767),k*2);
    hash.update(b);
  }
}
const pin=hash.digest('hex');
console.log(file, '23 original WT tables + 706560 rendered int16 samples SHA-256',pin);
let errors=0;
function check(test,label){console.log(test?'PASS':'FAIL',label);if(!test)errors++}
if(!before)check(pin===fs.readFileSync('tests/wt-original.sha256','utf8').trim(),'WT AM output unchanged at five speeds and three sample rates');
check(tables.length===32 && slot(p)===0 && p.loop===1 && p.color===61 && p.speed===1000,'WT AM only, 23 + 9, loop on, default 1x');
setVal(1,p,-25);check(p.speed===0 && valueName(1,p)==='0.000x','zero stop');
setVal(1,p,1);check(valueName(1,p)==='0.001x','fine motion at 0.001x');
setVal(1,p,2000);check(p.speed===1500 && valueName(1,p)==='1.500x','1.5x ceiling');
for(const [key,name,val] of [[6,'subOn',1],[7,'effect',1],[8,'effect',2],[23,'lockOn',1]]){
  let w={...defaults,specimen:4};
  choose(key,w);
  check(w[name]===val&&w.specimen===4,name+' '+val+' without changing wave');
}
const s=makeEngine(),t=tables[slot(p)];
setVal(1,p,0);configure(s,p,t.size,t.offset,48000);bang(s);
let energy=0;
for(let i=0;i<48000;i++) energy+=Math.abs(sample(s,pcm));
check(energy===0&&s.v.pos===0,'0x silence and no advance after trigger');
process.exitCode=errors?1:0;
