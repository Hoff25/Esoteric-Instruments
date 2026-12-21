// SPDX-License-Identifier: AGPL-3.0-only
const clip=(x,l=0,h=1)=>x<l?l:x>h?h:x;
const PARTS=['Kick','Snare','Closed hat','Open hat','Metal','Bass','Acid','Signal'];
const VOICES=['Analogue','Deep kick','Open 01','Closed 01','Wire snare','Hard kick','Shards','Tick','Rattle','Low tom','Bell','Rim','Drum','Sample'];
const LFO=['Saw','Square','Triangle','Sample & hold','Envelope'];
const DEST=['Pitch','Amp','Pan','Cutoff','Osc edit 1','Osc edit 2','Resonance','Drive','Insert A','Insert B','Send'];
const DIV=['1/16','1/8','1/32','1/8 T','1/16 T'];
const PATHS=['Parallel','1 → 2','2 → 3','1 → 2 → 3'];
const TIMES=[.0625,.125,1/6,.25,1/3,.5,2/3,.75,1,1.5,2,3,4];
const MODTIME=TIMES.concat([6,8,12,16,24,32]);
const timeNames=['1/64','1/32','1/16T','1/16','1/8T','1/8','1/4T','3/16','1/4','3/8','1/2','3/4','1/1','3/2','2/1','3/1','4/1','6/1','8/1'];
function rateText(x,sync=true,delay=false){return sync?timeNames[Math.round(x*(delay?12:18)/100)]:(.035*Math.pow(850,x/100)).toFixed(2)+' Hz'}
const NOTES=['C','C♯','D','D♯','E','F','F♯','G','G♯','A','A♯','B'];
const noteText=n=>NOTES[n%12]+(Math.floor(n/12)-1);
const FX=[['Bypass','A','B'],['Reverb','Time','Level'],['BPM delay','Time','Depth'],['Short delay','Time','Depth'],['Mod delay','Time','Depth'],['Grain shifter','Speed','Balance'],['Chorus / flanger','Speed','Depth'],['Phaser','Speed','Depth'],['Ring mod','Frequency','Balance'],['Talking mod','Formant','Offset'],['Pitch shift','Pitch','Balance'],['Compressor','Sensitivity','Attack'],['Distortion','Gain','Level'],['Decimator','Rate','Bits'],['Equalizer','Low gain','High gain'],['Low pass','Cutoff','Resonance'],['High pass','Cutoff','Resonance'],['Tape echo','Time','Feedback'],['Reverse echo','Time','Regeneration'],['Noise drive','Drive','Dirt'],['Dub plate','Decay','Tone'],['Overdrive','Drive','Color'],['Diffuse delay','Time','Feedback']];
const fields={
 level:[0,100],pan:[-50,50],pitch:[-24,24],decay:[0,100],cut:[0,100],res:[0,100],drive:[0,100],env:[-100,100],shape:[0,100],color:[0,100],glide:[0,100],amp:[0,1],filter:[0,3],roll:[1,4],bus:[0,3],send:[0,100],mod:[0,4],dest:[0,10],speed:[0,100],depth:[-100,100],sync:[0,1],reset:[0,1],a:[0,100],b:[0,100],mix:[0,100],fx:[0,FX.length-1],accent:[0,100],duck:[0,100],source:[0,13]
};
function makeTrack(i){
 const t={level:[90,53,56,54,37,59,39,35][i],pan:[0,-4,8,-9,12,0,-3,9][i],pitch:0,decay:[64,46,46,60,47,55,35,53][i],cut:[96,92,98,97,88,30,40,47][i],res:[5,9,0,2,20,23,78,59][i],drive:[40,17,5,12,26,32,31,20][i],env:[0,0,0,0,0,14,39,21][i],shape:[73,50,50,50,50,45,13,75][i],color:15,glide:35,amp:0,filter:0,roll:1,bus:[0,1,0,0,2,0,1,2][i],send:[0,20,0,0,21,0,39,40][i],mod:2,dest:3,speed:83,depth:0,sync:1,reset:0,a:44,b:63,mix:55,fx:[0,0,0,0,0,0,0,0][i],accent:56,duck:i===5?71:i>5?21:0,source:[0,0,0,0,11,0,0,0][i]};
 if(i===4)Object.assign(t,{mod:3,dest:0,speed:28,depth:21,fx:8,a:34,b:39});
 if(i===6)Object.assign(t,{depth:20,glide:49,fx:21,a:21,b:66,mix:21});
 if(i===7)Object.assign(t,{depth:21,speed:76,glide:67,color:46,mod:0,dest:5,fx:6,a:36,b:58,mix:36});
 return t;
}
function makeRow(){
 return {len:16,div:0,hit:Array(128).fill(0),note:Array(128).fill(36),gate:Array(128).fill(78),slide:Array(128).fill(0),rep:Array(128).fill(1)};
}
function updateCell(r,j,h,n=36,g=78,s=0,m=1){
 r.hit[j]=h;r.note[j]=n;r.gate[j]=g;r.slide[j]=s;r.rep[j]=m;
}
const acid=[
 [0,0,12,-1,0,7,0,0,-1,12,0,3,0,-1,15,7],
 [0,12,0,3,-1,7,10,-1,0,0,12,-1,3,0,7,-1],
 [0,0,1,0,12,-1,1,0,-1,15,12,0,7,0,1,12]
];
const riffs=[
 [19,-1,-1,24,-1,-1,27,-1,24,-1,-1,-1,15,-1,12,-1],
 [12,-1,24,-1,0,-1,-1,27,-1,24,19,-1,-1,-1,15,-1],
 [24,19,-1,-1,13,-1,12,-1,-1,7,12,-1,15,-1,13,-1]
];
function makeSet(index=0){
 const blank=index===3,k=blank?0:index,root=[29,31,28][k];
 const tracks=PARTS.map((_,i)=>makeTrack(i));
 const s={format:'rift.1',name:['Pressure line','Cold current','Relay fault','Blank set'][index],bpm:[156,145,169,156][index],swing:[51,54,50,50][index],vol:75,tracks,buses:[{fx:2,a:58,b:52,mix:68},{fx:1,a:63,b:68,mix:74},{fx:7,a:34,b:66,mix:46}],path:0,mute:Array(8).fill(0),scenes:[],macros:[50,50,0],slot:0};
 if(k===1){Object.assign(tracks[0],{pitch:-2,decay:69,drive:30});Object.assign(tracks[6],{shape:63,cut:33,res:67,env:44,depth:26});Object.assign(tracks[7],{shape:30,depth:23,dest:3,fx:9,mix:45});s.buses[0].fx=17;s.buses[1].fx=20;}
 if(k===2){Object.assign(tracks[0],{drive:62,decay:43});Object.assign(tracks[4],{source:10,fx:13,a:54,b:36});Object.assign(tracks[6],{shape:6,cut:36,res:82,env:36,fx:19,mix:21});s.buses[0].fx=4;tracks[1].source=8;}
 for(let n=0;n<8;n++){
  const rows=PARTS.map(()=>makeRow());
  const scene={name:['Pulse','Coil','Pressure','Break','Impact','Fracture','Hollow','Return'][n],bars:4,rows,lanes:[]};
  s.scenes.push(scene);if(blank)continue;
  const [kick,sn,hat,oh,met,bass,lead,top]=rows;
  const br=n===3||n===6, peak=n===2||n===4||n===7, thin=n===0;
  sn.len=met.len=lead.len=top.len=32; if(n===5) met.len=15;
  if(!br){
   for(const j of [0,4,8,12])updateCell(kick,j,j===0?2:1);
   if(n===5){kick.hit[12]=0;kick.hit[13]=2;kick.hit[15]=1}
   if(n===7)kick.hit[11]=1;
   if(k===1&&n===1){kick.hit[12]=0;kick.hit[14]=1}
   if(k===2&&peak){kick.hit[6]=1;kick.hit[15]=1}
   for(let j=0;j<16;j++){
    if(j%4===2||((j%4===3||j%4===1)&&(!thin||j%3===0))||(peak&&j%8===0))updateCell(hat,j,j%4===2?2:1);
    if(!thin&&j%4===2&&(peak||j!==6)) {hat.hit[j]=0;updateCell(oh,j,j===14?2:1);}
    const p=j%4;
    if((k===1?(p===2||j===7||j===13):k===2?(p>0&&j!==6&&j!==9):(p===2||p===3||p===1&&!thin))&&!(n===5&&j>=12)){
     const off=j===15&&n!==0?[7,3,1][k]:j===7&&peak?12:j===10&&n===1?3:0;
     updateCell(bass,j,p===2?2:1,root+off,p===2?83:58,j===14&&peak?1:0);
    }
   }
  }
  for(let j=0;j<32;j++){
   const h=j%16;
   if(!br&&!thin&&(j%8===4||j===27&&peak||j===31&&n===5))updateCell(sn,j,j%8===4?2:1,36,65,0,j===31?3:1);
   if(n===3&&(j===12||j>=24&&j%2===0))updateCell(sn,j,1,36,50,0,j>=28?3:1);
   if(!thin&&n!==6&&[3,9,14,18,23,26,29].includes(j))updateCell(met,j,(j===9||j===26)?2:1,36,64,0,j===29&&peak?2:1);
   let a=acid[k][(h+(n===5?3:0))%16];
   if(j===21||j===26&&peak)a=12;
   if(j===31&&n===7)a=19;
   if(k===1&&[1,6,9,13].includes(h))a=-1;
   if(k===2&&n===5&&j%3===0)a=-1;
   if(a>=0&&n!==6&&(!thin||[0,2,5,7,10,14].includes(h))){
    const slide=[1,5,10,14].includes(h)||j===24&&peak;
    updateCell(lead,j,[0,5,9,12,14].includes(h)?2:1,root+12+a+(j>15&&n===4&&h===5?5:0),slide?110:(h===0?88:55+(j*13%38)),slide?1:0);
   }
   const b=riffs[k][h];
   if(b>=0&&(peak&&j>=16||n===6||n===5||n===1&&j>=24||n===7))updateCell(top,j,h===0?2:1,root+12+b,n===6?265:127,h===0||h===8?1:0);
  }
  const lane=(track,key,curve,mode=0)=>scene.lanes.push({track,key,mode,values:Array.from({length:32},(_,j)=>Math.round(curve(j)))});
  lane(6,'cut',j=>tracks[6].cut+[0,3,10,14,1,7,-8,9][n]+(n===3?j*.57-6:6*Math.sin(TAU*j/32))+(j%8===5?4:0));
  if(n===3)lane(1,'level',j=>j<12?17:Math.min(62,15+2*(j-12)));
  if(n===6){lane(7,'cut',j=>35+j);lane(9,'a',j=>78+14*Math.sin(TAU*j/32))}
  if(n===5)lane(4,'pitch',j=>[0,3,-4,-7,7,-2,0,1][j%8],1);
  if(n===7)lane(8,'b',j=>46+Math.max(0,j-22)*3);
 }
 return s;
}
function checkSet(s){
 const check=b=>{if(!b)throw Error('Invalid RIFT set')};
 const num=(v,a,b)=>check(Number.isInteger(v)&&v>=a&&v<=b);
 const arr=(x,n)=>check(Array.isArray(x)&&x.length===n);
 const title=x=>check(typeof x==='string'&&x.length>0&&x.length<=40);
 check(s.format==='rift.1');title(s.name);num(s.bpm,80,220);num(s.swing,50,75);num(s.slot,0,7);num(s.vol,0,100);num(s.path,0,3);
 arr(s.tracks,8);arr(s.buses,3);arr(s.scenes,8);arr(s.macros,3);arr(s.mute,8);
 s.macros.forEach(x=>num(x,0,100));s.mute.forEach(x=>num(x,0,1));
 for(const t of s.tracks)for(const [k,lim] of Object.entries(fields))num(t[k],...lim);
 for(const b of s.buses)for(const k of ['fx','a','b','mix'])num(b[k],...fields[k]);
 for(const scene of s.scenes){
  title(scene.name);num(scene.bars,1,16);arr(scene.rows,8);check(Array.isArray(scene.lanes)&&scene.lanes.length<=24);
  for(const r of scene.rows){
   num(r.len,1,128);num(r.div,0,4);
   for(const [k,a,b] of [['hit',0,2],['note',12,108],['gate',5,800],['slide',0,1],['rep',1,4]]){arr(r[k],128);r[k].forEach(v=>num(v,a,b));}
  }
  for(const m of scene.lanes){
   num(m.track,0,10);num(m.mode,0,1);check(Object.hasOwn(fields,m.key)&&m.key!=='source'&&(m.track<8||['a','b','mix'].includes(m.key)));
   check(Array.isArray(m.values)&&m.values.length>0&&m.values.length<=128);
   for(const v of m.values)if(v!==null)num(v,...fields[m.key]);
  }
 }
 return s;
}
