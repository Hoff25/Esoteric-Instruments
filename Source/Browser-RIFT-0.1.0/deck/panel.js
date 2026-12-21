// SPDX-License-Identifier: AGPL-3.0-only
'use strict';
(()=>{
const {FX,LFO,DEST,DIV,PARTS,NOTES,VOICES,PATHS,fields,clip,rateText,noteText,makeSet,makeRow,checkSet}=Rift;
const $=q=>document.querySelector(q), $$=q=>Array.from(document.querySelectorAll(q));
const paths={play:'M6 4v16l13-8z',stop:'M5 5h14v14H5z',files:'M3 19V5h6l3 3h9v11z M3 11h18',edit:'M3 6h5m5 0h8M3 12h10m5 0h3M3 18h3m5 0h10 M8 4h5v4H8z M13 10h5v4h-5z M6 16h5v4H6z',vol:'M3 9h4l5-4v14l-5-4H3zM16 8q4 4 0 8M19 5q6 7 0 14',help:'M22 12a10 10 0 1 1-20 0 10 10 0 1 1 20 0M9 9a3 3 0 1 1 4 3q-1 .4-1 2M12 17v.2',undo:'M8 5 3 10l5 5M3 10h11q7 0 7 7v2',chain:'M10 7l2-2a5 5 0 0 1 7 7l-3 3a5 5 0 0 1-7 0M14 17l-2 2a5 5 0 0 1-7-7l3-3a5 5 0 0 1 7 0'};
for(const el of $$('i[data-icon]'))el.innerHTML=`<svg viewBox="0 0 24 24" aria-hidden="true"><path d="${paths[el.dataset.icon]}"/></svg>`;
const num2=x=>String(x).padStart(2,'0'),col=i=>i<5?'var(--lime)':i===5?'var(--teal)':i===6?'var(--acid)':'var(--purple)';
const esc=v=>String(v).replace(/[&<>"']/g,c=>'&#'+c.charCodeAt(0)+';');
let s=makeSet(),samples=Array(8).fill(null),sel=6,tab=0,page=0,tool=0,solo=0,chain=false,roll=false,echo=false;
let ctx,node,startup,playing=false,stamp=0,stat=null,pending=-1,rec=false,chunks=[],recFrames=0,busy=false,dirty=false;
let history=[],snapshot=null,copied=null,gesture=null,paint=null,trace=null,arm=false,focusLane=0,lanePage=0;
const part=i=>i<8?s.tracks[i]:s.buses[i-8],scene=()=>s.scenes[s.slot],row=()=>scene().rows[sel];
const tell=(v,err=false)=>{$('#message').textContent=v;$('#message').classList.toggle('error',err)};
const fail=e=>{console.error(e);tell(e.message||String(e),true)};
const send=(op,data={})=>node?.port.postMessage({op,...data});
const sync=()=>send('set',{s}),stage=()=>send('stage',{chain,roll,echo,solo});
const remember=()=>{history.push({s:structuredClone(s),bank:samples.slice()});if(history.length>32)history.shift();dirty=true};
function restore(x,all=false){
 const slot=s.slot;s=structuredClone(x.s);samples=x.bank.slice();trace=null;arm=false;
 if(playing&&!all)s.slot=slot;
 if(all){solo=0;chain=false;pending=-1;send('load',{s,samples})}
 else{samples.forEach((asset,i)=>{if(i<5)send('sample',{i,asset})});sync();if(!playing)send('cue',{n:s.slot})}
 redraw();
}
function mark(){snapshot={s:structuredClone(s),bank:samples.slice()};$('#back').disabled=false;tell('Snapshot stored in memory. Recall restores the set while keeping the current scene live.')}
function closeDialog(){$('#dialog').close()}
function dialog(title,content){
 $('#dialogBody').innerHTML=`<div class="dialogtop"><h2>${title}</h2><button data-act="close" aria-label="Close">✕</button></div>${content}`;
 if(!$('#dialog').open)$('#dialog').showModal();
}
function confirmAction(title,text,label,action){
 dialog(title,`<p>${esc(text)}</p><div class="bar"><button data-act="close">Cancel</button><button id="ok" class="big">${label}</button></div>`);
 $('#ok').onclick=()=>{closeDialog();action()};
}
function download(file,name,type){
 const u=URL.createObjectURL(new Blob([file],{type})),a=document.createElement('a');
 a.href=u;a.download=name;document.body.append(a);a.click();a.remove();setTimeout(()=>URL.revokeObjectURL(u),60000);
 tell('Requested '+name+' · Check your downloads.');
}
const src=id=>$('#'+id).textContent;
async function audio(){
 if(!startup)startup=(async()=>{
  if(!window.AudioContext)throw Error('Use a current desktop browser for audio.');
  ctx=new AudioContext({latencyHint:'interactive'});
  if(!ctx.audioWorklet)throw Error('AudioWorklet unavailable. Open the downloaded HTML in desktop Chrome or Edge.');
  const u=URL.createObjectURL(new Blob([src('engine'),'\n',src('audio')],{type:'text/javascript'}));
  try{await ctx.audioWorklet.addModule(u)}finally{URL.revokeObjectURL(u)}
  node=new AudioWorkletNode(ctx,'rift-stage',{numberOfInputs:0,numberOfOutputs:1,outputChannelCount:[2],processorOptions:{set:s}});
  node.onprocessorerror=()=>{halt();tell('Audio processor stopped. Save your set and reopen RIFT.',true)};
  node.port.onmessage=({data:m})=>{
   if(m.error)fail(Error(m.error));
   if(m.state&&playing)tick(m.state);
   if(m.chunk){
    if(m.l.length){chunks.push({l:m.l,r:m.r});recFrames+=m.l.length}
    if(m.done){
     rec=false;$('#rec').classList.remove('on');
     if(recFrames)renderJob({live:chunks,count:recFrames,rate:ctx.sampleRate},'live');
     chunks=[];recFrames=0;if(m.overflow)tell('Capture stopped because the tab was inactive. Saving the available audio.',true);
    }else if(recFrames>=ctx.sampleRate*300)send('endRec');
   }
  };
  node.connect(ctx.destination);send('load',{s,samples});stage();
 })().catch(e=>{startup=null;ctx?.close().catch(()=>{});throw e});
 const running=ctx?.resume();await startup;await running;
}
function redrawPlay(){
 $('#play span').textContent=playing?'Playing':'Play';$('#play').classList.toggle('on',playing);
 $('#audioStatus').textContent=playing?'LIVE':'READY';
 $('#chain').classList.toggle('on',chain);
 $('#rec').classList.toggle('on',rec);
}
async function start(record=false){
 const n=++stamp;$('#audioStatus').textContent='ARMING';
 try{await audio()}catch(e){if(n===stamp){halt();fail(e)}return}
 if(n!==stamp)return;
 if(record&&!rec){rec=true;chunks=[];recFrames=0;send('startRec');tell('Recording the master · Tap record again to download WAV. Five-minute limit per take.')}
 if(!playing){playing=true;stage();send('play');send('state')}
 redrawPlay();
}
function halt(){
 stamp++;playing=false;pending=-1;roll=echo=false;send('stop');trace=null;arm=false;
 stat=null;redrawPlay();showLive();drawScenes();drawSurface();position();
}
function toggleChain(){chain=!chain;stage();redrawPlay();tell(chain?'Chain on · Each scene plays its set number of bars.':'Chain off · Holding the current scene.')}
function cue(n){
 if(playing){pending=n===pending||n===s.slot?-1:n;send('cue',{n:pending});drawScenes()}
 else{s.slot=n;page=0;send('cue',{n});redraw()}
}
function showLive(){
 $('#low').className=stat?.returning?'armed':stat?.breakOn?'on':'';
 $('#low span').textContent=stat?.returning?'Next bar':stat?.breakOn?'Drop in':'Cut lows';
 $('#roll').classList.toggle('on',roll);$('#echo').classList.toggle('on',echo);
}
function tick(m){
 if(m.fault){halt();tell('Playback stopped after an audio fault.',true);return}
 const prev=stat;stat=m;if(!m.playing)return;
 if(m.slot!==s.slot){
  finishTrace();s.slot=m.slot;pending=m.pending;
  drawScenes();drawGrid();drawSurface();
 }else if(m.pending!==pending){pending=m.pending;drawScenes()}
 if(!prev||prev.breakOn!==m.breakOn||prev.returning!==m.returning)showLive();
 if(trace&&m.step>=trace.end)finishTrace();
 if(trace&&m.step!==prev?.step)writeMotion(trace.last);
 if(m.step!==prev?.step||prev?.pos.some((v,i)=>m.pos[i]!==v))position();
 $('#meter').value=m.peak;
 if(rec)$('#audioStatus').textContent='REC '+Math.floor(recFrames/ctx.sampleRate)+'s';
 else $('#audioStatus').textContent='LIVE';
}
setInterval(()=>{if(playing||rec)send('state')},30);
function position(){
 const now=stat?.step??-1;
 $('#position').textContent=num2((stat?.bar??0)%100+1)+'.'+num2(now<0?1:now%16+1);
 if(!stat)$('#meter').value=0;
 $$('.cell.now').forEach(e=>e.classList.remove('now'));
 $$('.stephead .current').forEach(e=>e.classList.remove('current'));
 if(stat){
  stat.pos.forEach((j,i)=>$('#pad'+i+'x'+j)?.classList.add('now'));
  $('#beat'+(now%16))?.classList.add('current');
 }
 const bars=scene().bars,total=16*bars;
 const line=$('.scene.on em');if(line)line.style.width=(stat?100*(stat.local%total+1)/total:0)+'%';
 $('#clockHint').textContent=stat?'Bar '+(1+Math.floor(stat.local/16)%bars)+' / '+bars:'Next bar';
 if(tab===3){const lane=scene().lanes[focusLane];$$('#motionGrid button').forEach(el=>el.classList.toggle('now',!!stat&&!!lane&&+el.dataset.point===stat.local%lane.values.length))}
}
function drawScenes(){
 $('#scenes').innerHTML=s.scenes.map((sc,i)=>`<button class="scene ${i===s.slot?'on':i===pending?'wait':''}" data-scene="${i}" aria-pressed="${i===s.slot}" title="${esc(sc.name)} · ${sc.bars} bars"><b>0${i+1}</b><span>${esc(sc.name)}</span><em></em></button>`).join('');
}
const label=(i,j)=>PARTS[i]+' '+(j+1);
function blocks(fn){return Array.from({length:4},(_,g)=>'<div class="four">'+Array.from({length:4},(_,j)=>fn(g*4+j)).join('')+'</div>').join('')}
function cell(i,j){
 const r=scene().rows[i],on=r.hit[j];
 return `<button type="button" class="cell ${j%4===0?'downbeat':''} ${on?'hit':''} ${on===2?'strong':''} ${r.slide[j]&&on&&i>=5?'sl':''} ${j>=r.len?'off':''}" id="pad${i}x${j}" data-i="${i}" data-j="${j}" aria-label="${label(i,j)}" aria-pressed="${!!on}" title="${label(i,j)} · ${i>=5?noteText(r.note[j])+' · ':''}Right-click to edit">${on&&i>=5?noteText(r.note[j]):''}${on&&r.rep[j]>1?'<em>×'+r.rep[j]+'</em>':''}</button>`;
}
const range=(key,i,val,name)=>`<input type="range" min="0" max="100" data-i="${i}" data-range="${key}" value="${val}" aria-label="${name}" title="${name}" style="--pct:${val}%">`;
function drawGrid(){
 $('#matrix').innerHTML=`<div class="stephead"><div class="part"><span>PART</span>LEVEL</div><div class="pattern">${blocks(j=>`<span id="beat${j}">${num2(page*16+j+1)}</span>`)}</div><span class="length">LEN</span></div>`+
 PARTS.map((name,i)=>`<div id="row${i}" class="entry" style="--col:${col(i)}"><div class="part"><button data-pick="${i}" class="name">${name}</button><button class="mute" data-mute="${i}" aria-label="Mute ${name}" title="Mute ${name}">M</button><button data-solo="${i}" class="solo" aria-label="Solo ${name}" title="Solo ${name}">S</button>${range('level',i,s.tracks[i].level,name+' level')}</div><div class="pattern">${blocks(j=>cell(i,j+16*page))}</div><button class="length" data-length="${i}" title="Set ${name} length">${scene().rows[i].len}</button></div>`).join('');
 $('#pageTitle').textContent='Page '+(page+1);
 highlight();lineTools();position();
}
function highlight(){
 $$('.entry').forEach((el,i)=>{
  el.classList.toggle('sel',i===sel);el.classList.toggle('muted',!!s.mute[i]||!!solo&&!(solo&(1<<i)));
  for(const [key,on] of [['mute',!!s.mute[i]],['solo',!!(solo&(1<<i))]]){
   const b=el.querySelector('.'+key);b.classList.toggle('on',on);b.setAttribute('aria-pressed',String(on));
  }
 });
}
const opts=(names,val)=>names.map((n,j)=>`<option value="${j}" ${val===j?'selected':''}>${esc(n)}</option>`).join('');
function lineTools(){
 const r=row();
 $('#lineTools').style.setProperty('--col',col(sel));
 $('#lineTools').innerHTML=`<b>${PARTS[sel]}</b><span>Length</span><input type="number" aria-label="Part length" id="len" min="1" max="128" value="${r.len}"><select id="div" aria-label="Step division">${opts(DIV,r.div)}</select><span class="spacer"></span><span id="inspect">${page*16+1}–${page*16+16} / 128 steps</span><span class="spacer"></span><button data-act="left" title="Rotate left">← Shift</button><button data-act="right" title="Rotate right">Shift →</button><button data-act="double">Double</button><button data-act="copy">Copy</button><button data-act="paste" ${copied?'':'disabled'}>Paste</button><button data-act="clear">Clear</button>`;
}
function select(i){sel=i;focusLane=Math.max(0,scene().lanes.findIndex(l=>l.track===sel));lanePage=0;highlight();lineTools();drawSurface()}
function setTool(n){tool=n;$$('[data-tool]').forEach((e,i)=>e.classList.toggle('active',n===i));tell(['Click or drag to enter steps. Right-click for pitch, gate and repeats.','Paint loud accents · drag a second time to remove.','Paint a glide from this note to the next step on a synth row.','Click any step to edit notes, length, accents and ratchets.'][n])}
function hit(i,j,mode,first=false){
 if(mode===2&&i<5){tell('Slide works on Bass, Acid and Signal.');return}
 if(first){select(i);if(mode===3){editStep(i,j);return}remember();const r=row();paint={i,mode,visited:new Set(),v:mode===0?Number(!r.hit[j]):mode===1?r.hit[j]===2?1:2:Number(!r.slide[j])}}
 if(!paint||paint.i!==i||paint.visited.has(j))return;
 paint.visited.add(j);const r=row();
 if(paint.mode===2){r.slide[j]=paint.v;if(!r.hit[j])r.hit[j]=1}
 else r.hit[j]=paint.v;
 if(j>=r.len){r.len=j+1;drawGrid()}else $('#pad'+i+'x'+j).outerHTML=cell(i,j);
 sync();
}
function editStep(i,j){
 select(i);const r=row(),n=r.note[j];
 dialog(PARTS[i]+' · Step '+(j+1),`<div class="bar"><label>State<select id="hitMode">${opts(['Rest','Hit','Accent'],r.hit[j]||1)}</select></label><label>Repeats<select id="rep">${opts(['1','2','3','4'],r.rep[j]-1)}</select></label><label>Gate %<input id="gate" type="number" min="5" max="800" value="${r.gate[j]}"></label></div>${i>=5?`<div class="bar"><label>Note<select id="pitch">${opts(NOTES,n%12)}</select></label><label>Octave<input id="oct" type="number" min="0" max="8" value="${Math.floor(n/12)-1}"></label><label><input id="slide" type="checkbox" ${r.slide[j]?'checked':''}> Slide</label></div>`:'<p>Drum gate length applies in Gate mode.</p>'}<div class="bar"><button id="rest">Remove</button><button class="big" id="apply">Apply</button></div>`);
 function put(remove){
  if(row()!==r){closeDialog();return tell('Scene changed · select the step again.')}
  remember();r.hit[j]=remove?0:+$('#hitMode').value;r.rep[j]=1+Number($('#rep').value);r.gate[j]=number($('#gate'),5,800);
  if(i>=5){r.note[j]=clip(+$('#pitch').value+12*(number($('#oct'),0,8)+1),12,108);r.slide[j]=+$('#slide').checked}
  if(r.hit[j])r.len=Math.max(r.len,j+1);sync();closeDialog();drawGrid();
 }
 $('#apply').onclick=()=>put(false);$('#rest').onclick=()=>put(true);
}


const names={level:'Level',pan:'Pan',pitch:'Pitch',decay:'Decay',cut:'Cutoff',res:'Resonance',drive:'Drive',env:'EG int',shape:'Osc edit 1',color:'Osc edit 2',glide:'Glide',amp:'Amp EG',filter:'Filter',roll:'Roll',bus:'Route',send:'Send',mod:'Wave',dest:'Target',speed:'Rate',depth:'Depth',sync:'Sync',reset:'Phase',a:'Edit 1',b:'Edit 2',mix:'Mix',fx:'Effect',accent:'Accent',duck:'Duck',source:'Source'};
const choices={mod:LFO,dest:DEST,sync:['Free Hz','BPM sync'],reset:['Free run','Retrigger'],filter:['LPF','HPF','BPF','BPF +'],amp:['Decay','Gate'],bus:['Direct','FX 1','FX 2','FX 3'],source:VOICES,fx:FX.map(x=>x[0]),roll:['','Off','×2','×3','×4']};
const titleOf=(i,k)=>i<0?['Squelch','Weight','Wash'][k]:k==='a'||k==='b'?FX[part(i).fx][k==='a'?1:2]:names[k];
function valueText(i,k,x){
 if(i<0)return String(x);
 const t=part(i);
 if(choices[k])return choices[k][x];
 if(k==='speed')return rateText(x,t.sync);
 if(k==='a'&&[2,4,17,18,22].includes(t.fx))return rateText(x,true,true);
 if(k==='a'&&t.fx===10)return Math.round((x-50)*.48)+' st';
 if(k==='pitch')return (x>0?'+':'')+x+' st';
 if(k==='pan')return x===0?'C':Math.abs(x)+(x<0?' L':' R');
 return String(x);
}
function knob(k,i=sel,label=titleOf(i,k)){
 const v=i===-1?s.macros[k]:part(i)[k],[lo,hi]=i<0?[0,100]:fields[k],x=280*(v-lo)/(hi-lo);
 const lane=scene().lanes.some(l=>l.track===i&&l.key===k);
 return `<div class="knob" tabindex="0" role="slider" aria-label="${label}" aria-valuenow="${v}" aria-valuemin="${lo}" aria-valuemax="${hi}" data-knob="${k}" data-i="${i}" style="--angle:${x}deg" title="${label} · drag vertically, Shift for fine, double-click to reset${lane?' · motion active':''}"><span>${label}${lane?' •':''}</span><div class="dial"></div><output>${valueText(i,k,v)}</output></div>`
}
const knobs=(...keys)=>'<div class="knobs">'+keys.map(k=>knob(k)).join('')+'</div>';
function choose(k,i=sel,label=names[k]){
 return `<label>${label}<select data-choice="${k}" data-i="${i}" aria-label="${names[k]}">${opts(choices[k],part(i)[k]).replace('<option value="0" ></option>','')}</select></label>`;
}
const rangeLabel=(k,i)=>`<label>${titleOf(i,k)}<output>${valueText(i,k,part(i)[k])}</output>${range(k,i,part(i)[k],titleOf(i,k))}</label>`;
function drawSurface(){
 const e=$('#surface'),t=part(sel),dr=sel<5;
 $('#selected').textContent=PARTS[sel];$('#editor').style.setProperty('--col',tab===4?'var(--lime)':col(sel));
 $$('.tabs [data-tab]').forEach((el,j)=>el.classList.toggle('active',tab===j));
 e.classList.toggle('rack',tab===4);
 if(tab===0){
  e.innerHTML=(dr?knobs('pitch','decay','cut','res','drive','pan','accent','duck'):knobs('cut','res','env','decay','drive','glide','shape','color'))+
  `<div class="paramrow">${dr?choose('source',sel,'')+'<button data-act="sample">Sample…</button>':''}${choose('filter',sel,'')+choose('amp',sel,'')+choose('roll')}<button data-act="more">More…</button></div>`;
 }else if(tab===1){
  e.innerHTML=`<div class="paramrow">${choose('mod')+choose('dest')+choose('sync',sel,'')+choose('reset',sel,'')}</div><div class="knobs">${knob('speed')+knob('depth')}<canvas id="wave" width="510" height="100" style="width:51%;height:62px"></canvas></div>`;wave();
 }else if(tab===2){
  e.innerHTML=`<div class="paramrow">${choose('fx',sel,'Insert')}${choose('bus')}<button data-act="rack">FX rack →</button></div>${knobs('a','b','mix','send','pan','duck')}`;
 }else if(tab===3)e.innerHTML=motionPane();
 else{
  e.innerHTML=`<div class="paramrow">${choose('bus',sel,PARTS[sel])}<label>Send ${range('send',sel,t.send,'Send')}</label><label>Chain <select id="path">${opts(PATHS,s.path)}</select></label></div>`+
    s.buses.map((b,j)=>`<div class="fxrow"><b>FX ${j+1}</b>${choose('fx',j+8,'')}${['a','b','mix'].map(k=>rangeLabel(k,j+8)).join('')}</div>`).join('');
 }
}
function wave(){
 const c=$('#wave');if(!c)return;
 const t=part(sel),g=c.getContext('2d');g.clearRect(0,0,510,100);g.lineWidth=2;g.strokeStyle='#495050';g.beginPath();g.moveTo(0,50);g.lineTo(510,50);g.stroke();g.strokeStyle=getComputedStyle($('#editor')).getPropertyValue('--col');g.lineWidth=3;g.beginPath();
 for(let j=0;j<510;j++){
  const p=j/510*(1+t.speed*.068),u=p%1;
  const y=[1-2*u,u<.5?1:-1,1-4*Math.abs(u-.5),[.18,-.71,.82,.39,-.88,-.22,.61,-.03][Math.floor(p)%8],Math.exp(-u*5)][t.mod];
  g.lineTo(j,50-y*t.depth*.46)
 }
 g.stroke();
}
function motionPane(){
 const lanes=scene().lanes;if(focusLane>=lanes.length)focusLane=lanePage=0;
 const a=lanes[focusLane],list=lanes.map(m=>(m.track<8?PARTS[m.track]:'FX '+(m.track-7))+' · '+titleOf(m.track,m.key));
 const header=`<div class="paramrow"><button id="write" class="${arm||trace?'on':''}" data-act="write">${trace?'Writing…':arm?'Armed':'● Write'}</button><select id="laneSelect" aria-label="Motion lane">${opts(list,focusLane)}</select><button data-act="addLane">+ Lane</button><span>${lanes.length}/24</span>${a?'<button data-act="removeLane">Remove</button>':''}</div>`;
 if(!a)return header+'<p class="hint">Add a lane or arm Write, then move a sound or FX control while playing.</p>';
 const [lo,hi]=fields[a.key];
 if(lanePage*16>=a.values.length)lanePage=0;
 return header+`<div id="motionGrid">${a.values.slice(lanePage*16,lanePage*16+16).map((v,j)=>`<button data-point="${lanePage*16+j}" class="${v==null?'skip':''}" title="Drag to write · Right-click to skip" style="--h:${v===null?0:100*(v-lo)/(hi-lo)}%">${v??'–'}</button>`).join('')}</div><div class="paramrow"><select id="mode" aria-label="Motion interpolation" ${a.track>=8||['amp','roll','filter','bus','mod','dest','sync','reset','fx'].includes(a.key)?'disabled':''}>${opts(['Smooth','Trig hold'],a.mode)}</select><span>${a.values.length} steps · Right-click skips</span><button data-act="lanePage">Page ${lanePage+1} ›</button></div>`
}
function newLane(i,k,n){
 const list=scene().lanes;let j=list.findIndex(l=>l.track===i&&l.key===k);
 if(j<0){
  if(list.length===24){tell('All 24 lanes are occupied. Remove a lane first.',true);return null}
  j=list.length;list.push({track:i,key:k,mode:+['amp','roll','filter','bus','mod','dest','sync','reset','fx'].includes(k),values:Array(n).fill(part(i)[k])});
 }
 focusLane=j;lanePage=0;return list[j];
}
function motionSend(){send('motion',{slot:s.slot,lanes:scene().lanes})}
function beginTrace(i,k){
 if(!arm||!playing||!stat||i<0||k==='source')return;
 const n=i<8?scene().rows[i].len:Math.min(128,scene().bars*16);
 const lane=newLane(i,k,n);
 if(!lane)return;
 lane.values=Array(n).fill(part(i)[k]);
 trace={lane,start:stat.step,end:stat.step+n,last:part(i)[k],base:stat.local,at:-1};
 arm=false;tell('Writing '+titleOf(i,k)+' for one cycle.');badge();
}
function writeMotion(v){
 if(!trace||!stat)return;
 const p=trace,l=p.lane.values;
 const age=Math.min(l.length-1,stat.step-p.start);
 for(let j=p.at+1;j<=age;j++)l[(p.base+j)%l.length]=p.last;
 l[(p.base+age)%l.length]=v;p.at=age;p.last=v;motionSend();
}
function finishTrace(){
 if(trace){if(stat&&stat.step>=trace.end)writeMotion(trace.last);tell('Motion stored · '+trace.lane.values.length+' steps.');trace=null}
 badge();if(tab===3)drawSurface();
}
function badge(){const el=$('[data-tab="3"]');el.textContent=trace?'● Writing':arm?'● Armed':'Motion';el.style.color=arm||trace?'#ff8b79':''}
function more(){
 dialog(PARTS[sel]+' · Voice',`<div class="knobs">${['pitch','pan','accent','duck','level'].map(k=>knob(k)).join('')}</div><hr><div class="knobs">${knob('env')+knob('shape',sel,sel===0?'Body':'Osc edit 1')+knob('color',sel,sel<5?'Tone':'Osc edit 2')}</div><p>Duck follows the kick. Accent adjusts hit contrast. Osc edit 1 blends saw and pulse on synths. Osc edit 2 adds a detuned sub and changes pulse width.</p>`);
}
function addLane(){
 dialog('Assign motion',`<div class="bar"><select id="laneTrack">${opts([...PARTS,'FX 1','FX 2','FX 3'],sel)}</select><select id="destKey"></select><label>Steps <input id="laneLen" type="number" min="1" max="128" value="${row().len}"></label></div><div class="bar"><button id="doLane" class="big">Open lane</button></div>`);
 $('#laneTrack').onchange=()=>{
  const i=+$('#laneTrack').value;
  $('#destKey').innerHTML=(i<8?Object.keys(fields).filter(k=>k!=='source'):['a','b','mix']).map(k=>`<option value="${k}">${names[k]}</option>`).join('');
  $('#laneLen').value=i<8?scene().rows[i].len:Math.min(128,scene().bars*16);
 };$('#laneTrack').onchange();
 $('#doLane').onclick=()=>{remember();newLane(+$('#laneTrack').value,$('#destKey').value,number($('#laneLen'),1,128));closeDialog();motionSend();drawSurface()};
}
function assign(i,k,val){
 if(i===-1){s.macros[k]=val;send('move',{i:+k,v:val});return}
 const t=part(i),old=t[k];
 if(arm)beginTrace(i,k);
 const lane=scene().lanes.find(l=>l.track===i&&l.key===k);
 if(trace&&trace.lane===lane)writeMotion(val);
 else if(lane){
  const [lo,hi]=fields[k];lane.values=lane.values.map(v=>v==null?null:choices[k]?val:clip(v+val-old,lo,hi));motionSend()
 }
 t[k]=val;send('edit',{i,k,v:val});
}
function param(el,v){
 const i=+el.dataset.i,k=el.dataset.knob??el.dataset.range;
 const [lo,hi]=i<0?[0,100]:fields[k];v=clip(Math.round(v),lo,hi);assign(i,k,v);
 const name=titleOf(i,k),str=valueText(i,k,v);

 for(const x of $$(`[data-i="${i}"][data-knob="${k}"],[data-i="${i}"][data-range="${k}"]`)){
  if(x.dataset.knob!=null){x.style.setProperty('--angle',280*(v-lo)/(hi-lo)+'deg');x.setAttribute('aria-valuenow',v);x.querySelector('output').textContent=str}
  else{x.value=v;x.style.setProperty('--pct',v+'%');const out=x.parentElement.querySelector('output');if(out)out.textContent=str}
 }
 tell((i<0?'Performance':i<8?PARTS[i]:'FX '+(i-7))+' · '+name+'  '+str+(trace?' · recording motion':''));
 wave();
}
function number(el,a,b){const n=clip(Math.round(+el.value||0),a,b);el.value=n;return n}
function redraw(){
 $('#title').textContent=s.name;$('#tempo').value=s.bpm;$('#volume').value=s.vol;$('#volume').style.setProperty('--pct',s.vol+'%');$('#swing').value=s.swing;
 $('#macros').innerHTML=[0,1,2].map(k=>knob(k,-1)).join('');
 $('#back').disabled=!snapshot;redrawPlay();drawScenes();drawGrid();drawSurface();showLive();badge()
}


function arrange(){
 dialog('Scene chain',`<p>Play in order, then loop. Pick any scene during playback to override the next change.</p>
 ${s.scenes.map((q,i)=>`<div class="bar"><span class="mono">0${i+1}</span><input aria-label="Name ${i+1}" class="scName" maxlength="14" value="${esc(q.name)}"><label>Bars<input aria-label="Bars ${i+1}" type="number" min="1" max="16" class="scBars" value="${q.bars}"></label></div>`).join('')}
 <div class="bar"><label>Copy the current scene to<select id="copyTo">${opts(['—',...s.scenes.map((q,j)=>(j+1)+' · '+q.name)],0)}</select></label></div><p>Copy replaces the target notes and motion. Undo restores them.</p><div class="bar"><button id="applyScenes" class="big">Apply</button></div>`);
 const from=s.slot;
 $('#applyScenes').onclick=()=>{
  remember();
  s.scenes.forEach((q,i)=>{q.name=$$('.scName')[i].value.trim()||q.name;q.bars=number($$('.scBars')[i],1,16)});
  const to=Number($('#copyTo').value)-1;
  if(to>=0&&to!==from){s.scenes[to].rows=structuredClone(s.scenes[from].rows);s.scenes[to].lanes=structuredClone(s.scenes[from].lanes)}
  closeDialog();sync();redraw()
 };
}
const filename=()=>s.name.replace(/[^a-z0-9-]+/ig,'-').slice(0,40)||'Rift';
function sampleMenu(){
 if(sel>=5){tell('Select a drum row to load a sample.');return}
 dialog('Sample · '+PARTS[sel],`<p>${samples[sel]?'Loaded into this part · '+esc(samples[sel].name):'No user sample loaded on this drum.'}</p><div class="bar"><button data-act="import" class="big">Import audio</button><button data-act="resample">Resample one bar</button></div><p>Import takes the first 8 seconds in mono. Resample renders the first bar of the current scene with the current mute and solo choices. Both replace the selected drum sound across all scenes. Undo restores it.</p>`);
}
function loadSample(i,asset){
 remember();samples[i]=asset;s.tracks[i].source=13;send('sample',{i,asset});sync();drawSurface();tell(PARTS[i]+' · '+asset.name+' · '+(asset.pcm.length/asset.rate).toFixed(2)+' s. Undo restores the previous voice.')
}
let sampleTarget=0;
$('#sampleFile').onchange=async e=>{
 const f=e.target.files[0];e.target.value='';if(!f)return;
 const i=sampleTarget,session=s;
 try{
  if(f.size>65000000)throw Error('Choose an audio file smaller than 65 MB.');
  const ac=new OfflineAudioContext(1,1,48000);
  const a=await ac.decodeAudioData(await f.arrayBuffer());
  const pcm=new Float32Array(Math.min(a.length,a.sampleRate*8));
  for(let n=0;n<a.numberOfChannels;n++){const x=a.getChannelData(n);for(let j=0;j<pcm.length;j++)pcm[j]+=x[j]/a.numberOfChannels}
  for(let j=0;j<pcm.length;j++)pcm[j]=clip(pcm[j]||0,-1,1);
  if(s!==session)throw Error('Set changed during import. Try again.');
  loadSample(i,{pcm,rate:a.sampleRate,name:f.name.slice(0,100)});
 }catch(e){fail(e)}
};
function pack(asset){
 if(!asset)return null;
 const x=new Uint8Array(asset.pcm.buffer);let a='';
 for(let i=0;i<x.length;i+=16384)a+=String.fromCharCode(...x.subarray(i,i+16384));
 return {rate:asset.rate,name:asset.name,pcm:btoa(a)};
}
function unpack(asset){
 if(!asset)return null;
 if(!Number.isInteger(asset.rate)||asset.rate<8000||asset.rate>192000||typeof asset.name!=='string'||asset.name.length>150||typeof asset.pcm!=='string')throw Error('Invalid sample');
 const a=atob(asset.pcm);
 if(!a.length||a.length%4||a.length>32*asset.rate)throw Error('Invalid sample size');
 const x=new Uint8Array(a.length);for(let j=0;j<x.length;j++)x[j]=a.charCodeAt(j);
 const pcm=new Float32Array(x.buffer);if(pcm.some(v=>!Number.isFinite(v)||Math.abs(v)>1.01))throw Error('Invalid audio');
 return {rate:asset.rate,pcm,name:asset.name};
}
function load(x){
 if(rec||busy)return tell('Finish the recording or export before replacing the set.');
 const accept=()=>{halt();snapshot=copied=null;history=[];page=0;sel=6;tab=0;dirty=false;restore(x,true);tell('Loaded '+s.name+' · Press Space to play.')};
 if(dirty)confirmAction('Replace current set?','Unsaved edits and your in-memory snapshot will be lost. Save the current set first if you need it.','Replace',accept);
 else accept();
}
$('#loadFile').onchange=async e=>{
 const f=e.target.files[0];e.target.value='';if(!f)return;
 try{
  if(f.size>30000000)throw Error('File is too large');
  const data=JSON.parse(await f.text(),(k,v)=>['__proto__','constructor','prototype'].includes(k)?undefined:v);
  checkSet(data.set);
  if(!Array.isArray(data.samples)||data.samples.length!==8)throw Error('Bad sample bank');
  const bank=data.samples.map(unpack);
  for(let i=0;i<5;i++)if(data.set.tracks[i].source===13&&!bank[i])throw Error('Missing sample');
  load({s:data.set,bank});
 }catch{tell('Could not open this RIFT set. Current music unchanged.',true)}
};
function renderJob(request,kind){
 if(busy&&kind!=='live'){tell('An export is already running.');return}
 const set=s,base=filename(),target=sel,doc=scene().name;
 const u=URL.createObjectURL(new Blob([src('engine'),'\n',src('io'),'\n',src('worker')],{type:'text/javascript'}));
 const w=new Worker(u);busy=true;
 const finish=()=>{w.terminate();URL.revokeObjectURL(u);busy=false};
 w.onerror=e=>{finish();fail(Error(e.message||'Export failed'))};
 w.onmessage=({data:m})=>{
  if(m.progress!=null){tell('Rendering '+kind+' · '+m.progress+'%');return}
  finish();if(m.error)return fail(Error(m.error));
  if(m.pcm){if(set!==s)return tell('Set changed during render. Sample discarded.');loadSample(target,{name:doc+' • one bar',pcm:m.pcm,rate:m.rate});return}
  download(m.file,base+'-'+kind+'.wav','audio/wav');
 };
 const xfer=request.live?request.live.flatMap(c=>[c.l.buffer,c.r.buffer]):[];
 w.postMessage(request.live?request:{s,samples,solo,...request},xfer);
 tell('Rendering '+kind+'…');
}
function files(){
 dialog('Sets & audio',`<div class="bar"><input id="setName" value="${esc(s.name)}" maxlength="24" aria-label="Set name"><button data-act="save" class="big">Save set</button><button data-act="open">Open…</button></div>
 <p>Save all eight scenes, sounds, motion and samples in a .rift file. Check your download before closing.</p>
 <h3>Factory sets</h3><div class="bar">${['Pressure line · 156','Cold current · 145','Relay fault · 169','Blank'].map((n,j)=>`<button data-load="${j}">${n}</button>`).join('')}</div>
 <h3>24-bit stereo WAV</h3><div class="bar"><button data-act="bounce">Scene · ${scene().bars} bars</button><button data-act="full">Chain · ${s.scenes.reduce((n,q)=>n+q.bars,0)} bars</button><button data-act="record">${rec?'Finish take':'Record live'}</button></div>
 <p>Exports start on beat one with current levels, mutes, solo and macros. Record live captures your actual gestures and transitions for up to five minutes at a time.</p>
 <hr><p>RIFT 0.1.0 · Esoteric Instruments · AGPL-3.0-only<br>Built on Virtualtribe 0.3.1. Independent software instrument with original sounds and effects.</p>`);
 $('#setName').onchange=e=>{if(e.target.value.trim()){remember();s.name=e.target.value.trim();$('#title').textContent=s.name}};
}
function help(){
 dialog('Playing RIFT',`<p>Start at low volume. Press <kbd>Space</kbd> and let Pulse settle. Turn Squelch, hold <kbd>E</kbd> over the end of a phrase, then tap <kbd>B</kbd> to cut the kick and bass. Tap <kbd>B</kbd> again for the next downbeat. <kbd>Esc</kbd> stops playback and clears tails.</p>
 <h3>Build the arrangement</h3><p>Use <kbd>1</kbd>–<kbd>8</kbd> to cue scenes, or <kbd>C</kbd> to chain them. The sliders icon edits scene names, durations and copies. Each scene has its own sequences and motion. All scenes share the sound controls and mix. Hold <kbd>F</kbd> for a snare roll. Snapshot remembers a set. <kbd>R</kbd> recalls it while the active scene continues.</p>
 <h3>Program parts</h3><p>Click a name to select. M mutes and S solos. Drag across steps to paint. Right-click for pitch, gate, slide, repeats and accents. Page arrows reach 128 steps. Each part can run at its own rate and length. Length changes retain hidden notes. Open and closed hats choke each other.</p>
 <h3>Shape the sound</h3><p>Drag knobs vertically. Shift is fine adjustment. Double-click resets. Insert affects one track. Route sends a portion to a shared processor. FX rack links processors in series. Squelch sweeps the two high synths. Weight drives kick and bass. Wash removes low end and feeds tape echo.</p>
 <h3>Motion</h3><p>While playing, arm Write, then move a parameter on Sound, Mod, Insert or FX rack. Recording starts at the first movement for one part cycle. Rack motion follows the scene, up to 128 steps. A dot marks an automated control. Moving it shifts its curve. Edit bars by dragging. Right-click skips a point. Smooth interpolates and Trig hold samples on hits.</p>
 <h3>Capture</h3><p>Record starts a live WAV take. Tap it again to download. Use the folder for sets and exports. On a drum, Sound → Sample imports audio or resamples one bar. Save before closing. <kbd>Ctrl</kbd> + <kbd>Z</kbd> undoes edits.</p>`);
}


let taps=[];
function tap(){
 const t=performance.now();
 if(t-(taps.at(-1)||0)>1100)taps=[];
 taps.push(t);if(taps.length>6)taps.shift();
 if(taps.length>1){s.bpm=clip(Math.round(60000*(taps.length-1)/(t-taps[0])),80,220);$('#tempo').value=s.bpm;send('edit',{i:-1,k:'bpm',v:s.bpm});dirty=true}
}
function moveRow(act){
 const r=row();
 if(act==='copy'){copied=structuredClone(r);lineTools();tell(PARTS[sel]+' copied. Pick a row or scene, then Paste.');return}
 if(act==='paste'&&!copied)return;
 remember();
 const a=['hit','note','gate','slide','rep'];
 if(act==='paste')scene().rows[sel]=structuredClone(copied);
 else if(act==='clear'){r.hit.fill(0);r.rep.fill(1);r.slide.fill(0)}
 else if(act==='double'){
  const n=Math.min(128,r.len*2);for(const k of a)for(let j=r.len;j<n;j++)r[k][j]=r[k][j-r.len];r.len=n;
 }else for(const k of a){
  const copy=r[k].slice(0,r.len);
  for(let j=0;j<r.len;j++)r[k][j]=copy[(j+r.len+(act==='left'?1:-1))%r.len];
 }
 drawGrid();sync();
}
function act(key){
 switch(key){
  case 'play':if(playing)halt();else start();break;
  case 'stop':halt();break;
  case 'record':closeDialog();if(rec)send('endRec');else if(!busy)start(true);else tell('Wait for the export to finish.');break;
  case 'chain':toggleChain();break;
  case 'mark':mark();break;
  case 'restore':if(snapshot){remember();restore(snapshot);tell('Snapshot recalled.')}break;
  case 'tap':tap();break;
  case 'undo':if(history.length){dirty=true;restore(history.pop());tell('Undid last edit.')}else tell('No edits to undo.');break;
  case 'low':if(playing){send('low');tell('Cut lows removes kick and bass. Drop in queues their return.')}else tell('Start playback to cut the low end.');break;
  case 'prev':case 'next':case 'pages':page=key==='pages'?Math.floor(Math.max(0,stat?.pos[sel]||0)/16):(page+(key==='next'?1:7))%8;drawGrid();break;
  case 'left':case 'right':case 'copy':case 'paste':case 'double':case 'clear':moveRow(key);break;
  case 'more':more();break;
  case 'rack':tab=4;drawSurface();break;
  case 'write':if(trace)finishTrace();else arm=!arm;badge();drawSurface();tell(arm?'Armed · Start playback and move one sound, modulation or FX control.':'Motion write off.');break;
  case 'addLane':addLane();break;
  case 'removeLane':remember();trace=null;scene().lanes.splice(focusLane,1);focusLane=lanePage=0;motionSend();drawSurface();badge();break;
  case 'lanePage':lanePage=(lanePage+1)%Math.ceil(scene().lanes[focusLane].values.length/16);drawSurface();break;
  case 'close':closeDialog();break;
  case 'arrange':arrange();break;
  case 'files':files();break;
  case 'help':help();break;
  case 'sample':sampleMenu();break;
  case 'import':sampleTarget=sel;closeDialog();$('#sampleFile').click();break;
  case 'resample':closeDialog();renderJob({sample:true},'sample');break;
  case 'open':closeDialog();$('#loadFile').click();break;
  case 'save':checkSet(s);download(JSON.stringify({set:s,samples:samples.map(pack)}),filename()+'.rift','application/json');dirty=false;closeDialog();break;
  case 'bounce':case 'full':closeDialog();renderJob({all:key==='full'},key==='full'?'chain':'scene');break;
 }
}
function setHold(key,on){if(key==='roll')roll=on;if(key==='echo')echo=on;stage();showLive()}
function dragPoint(el,y,skip=false){
 const l=scene().lanes[focusLane],j=+el.dataset.point;
 if(!l)return;
 const rect=el.getBoundingClientRect(),[lo,hi]=fields[l.key],a=clip((rect.bottom-y)/rect.height);
 l.values[j]=skip?null:Math.round(lo+(hi-lo)*a);el.style.setProperty('--h',100*a+'%');el.classList.toggle('skip',skip);el.textContent=l.values[j]??'–';motionSend();
}
document.addEventListener('pointerdown',e=>{
 const el=e.target.closest('button,.knob,input,select');if(!el||e.button!==0)return;
 const d=el.dataset;
 if(d.j!=null){e.preventDefault();hit(+d.i,+d.j,e.altKey?3:e.shiftKey?1:tool,true)}
 else if(d.knob!=null){
  e.preventDefault();el.focus({preventScroll:true});remember();gesture={el,y:e.clientY,v:+el.getAttribute('aria-valuenow')};
 }else if(d.hold){e.preventDefault();gesture={hold:d.hold};setHold(d.hold,true)}
 else if(d.point!=null){e.preventDefault();remember();gesture={point:true};dragPoint(el,e.clientY)}
 else if(el.type==='range')remember();
});
document.addEventListener('pointermove',e=>{
 if(gesture?.el){
  const {el,y,v}=gesture,span=+el.getAttribute('aria-valuemax')- +el.getAttribute('aria-valuemin');
  param(el,v+(y-e.clientY)*span/(e.shiftKey?640:135));return;
 }
 if(paint||gesture?.point){
  const el=document.elementFromPoint(e.clientX,e.clientY)?.closest('button');
  if(!el)return;
  if(paint&&el.dataset.j!=null)hit(+el.dataset.i,+el.dataset.j,paint.mode);
  if(gesture?.point&&el.dataset.point!=null)dragPoint(el,e.clientY)
 }else{
  const c=e.target.closest('.cell');if(c){const i=+c.dataset.i,j=+c.dataset.j,r=scene().rows[i];$('#inspect').textContent=label(i,j)+' · '+(r.hit[j]?(i>=5?noteText(r.note[j])+'  '+r.gate[j]+'%  ':'')+(r.hit[j]===2?'Accent':'Hit')+(r.slide[j]?' →':''):'Rest')}
 }
});
function release(){if(gesture?.hold)setHold(gesture.hold,false);gesture=null;paint=null}
window.addEventListener('pointerup',release);window.addEventListener('pointercancel',release);
window.addEventListener('blur',()=>{release();setHold('echo',false);setHold('roll',false)});
document.addEventListener('contextmenu',e=>{
 const b=e.target.closest('button');if(!b)return;
 if(b.dataset.j!=null){e.preventDefault();editStep(+b.dataset.i,+b.dataset.j)}
 if(b.dataset.point!=null){e.preventDefault();remember();dragPoint(b,0,true)}
});
document.addEventListener('dblclick',e=>{
 const el=e.target.closest('.knob');if(!el)return;
 const i=+el.dataset.i,k=el.dataset.knob,t=makeSet();
 param(el,i<0?t.macros[k]:i<8?t.tracks[i][k]:t.buses[i-8][k]);
});
document.addEventListener('click',e=>{
 const el=e.target.closest('button');if(!el)return;
 const d=el.dataset;
 if(d.act)act(d.act);
 else if(d.load!=null){closeDialog();load({s:makeSet(+d.load),bank:Array(8).fill(null)})}
 else if(d.scene!=null)cue(+d.scene);
 else if(d.tool!=null)setTool(+d.tool);
 else if(d.tab!=null){tab=+d.tab;drawSurface()}
 else if(d.pick!=null)select(+d.pick);
 else if(d.length!=null){select(+d.length);$('#len').focus();$('#len').select()}
 else if(d.mute!=null){remember();s.mute[+d.mute]^=1;sync();highlight()}
 else if(d.solo!=null){solo^=1<<+d.solo;stage();highlight()}
 else if(d.j!=null&&e.detail===0){hit(+d.i,+d.j,tool,true);paint=null}
});
document.addEventListener('input',e=>{
 const el=e.target;
 if(el.id==='volume'){s.vol=+el.value;el.style.setProperty('--pct',s.vol+'%');send('edit',{i:-1,k:'vol',v:s.vol});dirty=true}
 else if(el.dataset.range)param(el,+el.value)
});
document.addEventListener('change',e=>{
 const el=e.target,d=el.dataset;
 if(d.choice){
  const i=+d.i;
  if(d.choice==='source'&&+el.value===13&&!samples[i]){drawSurface();act('import');return}
  remember();assign(i,d.choice,+el.value);if(d.choice==='source')send('sample',{i,asset:samples[i]});drawSurface()
 }else if(el.id==='tempo'||el.id==='swing'){
  remember();s.bpm=number($('#tempo'),80,220);s.swing=number($('#swing'),50,75);sync()
 }else if(el.id==='len'||el.id==='div'){remember();row().len=number($('#len'),1,128);row().div=+$('#div').value;sync();drawGrid()}
 else if(el.id==='path'){remember();s.path=+el.value;sync()}
 else if(el.id==='laneSelect'){focusLane=+el.value;lanePage=0;drawSurface()}
 else if(el.id==='mode'){remember();scene().lanes[focusLane].mode=+el.value;motionSend()}
});
window.addEventListener('keydown',e=>{
 if($('#dialog').open)return;
 if(e.key==='Escape'){halt();return}
 if(e.target.matches('input:not([type=range]),select')){if(e.key==='Enter')e.target.blur();return}
 if(e.code==='Space'){e.preventDefault();if(!e.repeat)act('play');return}
 if(e.target.matches('.knob')&&e.key.startsWith('Arrow')){
  e.preventDefault();if(!e.repeat)remember();
  param(e.target,+e.target.getAttribute('aria-valuenow')+(['ArrowUp','ArrowRight'].includes(e.key)?1:-1));return;
 }
 if(e.repeat)return;
 const k=e.key.toLowerCase();
 if(e.ctrlKey||e.metaKey){if(k==='z'){e.preventDefault();act('undo')}return}
 if(/^[1-8]$/.test(k))cue(+k-1);
 else if(k==='f'||k==='e')setHold(k==='f'?'roll':'echo',true);
 else if(['c','r','b','?'].includes(k))act(({c:'chain',r:'restore',b:'low','?':'help'})[k]);
});
window.addEventListener('keyup',e=>{if(e.code==='KeyF')setHold('roll',false);if(e.code==='KeyE')setHold('echo',false)});
window.addEventListener('beforeunload',e=>{if(dirty||rec||busy){e.preventDefault();e.returnValue=''}});
redraw();
})();
