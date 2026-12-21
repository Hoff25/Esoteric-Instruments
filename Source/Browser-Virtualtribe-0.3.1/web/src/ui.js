// SPDX-License-Identifier: AGPL-3.0-only
(() => {
'use strict';
const $=q=>document.querySelector(q), all=q=>document.querySelectorAll(q);
const esc=x=>String(x).replaceAll('&','&amp;').replaceAll('<','&lt;').replaceAll('>','&gt;').replaceAll('"','&quot;');
const seq=(n,f)=>Array.from({length:n},(_,i)=>f(i)).join(''), clamp=(v,l,h)=>Math.max(l,Math.min(v,h));
const pad=(v,n=2)=>String(v).padStart(n,'0'), midi=x=>['C','C♯','D','D♯','E','F','F♯','G','G♯','A','A♯','B'][x%12]+(Math.floor(x/12)-1);
const decimal=v=>(v/10).toFixed(1), plus=v=>v+1;
const codes=['01','6A','6B','S1','02','S2','AC'], names=['Kick','Open Hat','Closed Hat','Bass','Snare','Answer','Accent'];
const divisions=['1/16','1/8','1/32','1/8 T','1/16 T'], presets=['After 16','Response','Night Relay','Untitled'];
const sounds=['Model','Clean Kick','Clean Wash','Clean Tick','Clean Snare','Drive Kick','Drive Wash','Drive Tick','Drive Snare','Metal Bell','Metal Ride','Metal Rivet','Metal Drum'];
const tabs=['Mix','Track','Sound','FX','Fill','Live'], fills=['Repeat','Random','Continue','Answer'];
const synth=i=>i===3||i===5, drum=i=>i<6&&!synth(i);
let s=VTSessions.preset(0), bank=Array(32).fill(null), name=presets[0], dirty=false, part=3, view=0, step=0,page=0,mode='Tap',gen=false;
let req, draft, undo, live, capture, armed=false, playing=false, state, pending=-1, drag, knobs=[], timer, saveId=0, ideaId=0, savedCopy=null;
const pat=()=>s.patterns[s.slot],len=(i=part)=>i===6?16:pat().length[i], key=k=>k+(part===5?'2':'');
const slot=()=>s.slot?'B':'A', label=i=>codes[i]+' · '+names[i];
const text=(q,v)=>{const a=$(q);if(a&&a.textContent!==String(v))a.textContent=v};
function say(t){text('#tip',t);$('#tip').classList.add('message');clearTimeout(timer);timer=setTimeout(()=>$('#tip').classList.remove('message'),4200)}
const msg=e=>say(e.message||String(e));
let ctx, processor, core, analyser, init, epoch=0, waiting=false, starting=false, wave, lastDraw=0;
function send(cmd,...args){
 if(!processor)return;
 if(core){
   if(cmd==='status')receive({tag:epoch,state:core.status()});
   else if(cmd==='meet')receive({tag:epoch,beats:core.meet(...args)});
   else core[cmd](...structuredClone(args));
 }else processor.port.postMessage({cmd,args,tag:epoch});
}
function receive({tag,state:st,beats,error}){
 if(tag!==epoch)return;
 if(error){say(error);return}
 if(beats!==undefined){say(beats>=0?'Delay throw when this step meets the kick in '+beats.toFixed(2)+' beats.':'No meeting found. Select a sounding step and check both tracks are audible.');return}
 if(!st)return;
 waiting=false;
 if(st.fault){stop();send('load',s,bank);say('Engine reset after an audio fault.');return}
 if(!playing||!st.playing)return;
 state=st;pending=st.pending;
 if(s.slot!==st.slot){
    discard();s.slot=st.slot;resetEditor();changed();draw();say('Playing pattern '+slot());
 }
 if(capture&&st.bar>=0){
    const n=Math.floor((st.bar+st.progress-capture.origin)*16);
    while(capture.next<16&&capture.next<=n)capture.points[capture.next++]=pat().cutoff;
    if(n>=16){
      pat().lane={valid:1,phase:capture.origin%1,points:capture.points};
      capture=null;armed=false;if(!pat().motion)pat().motion=1;
      send('manual',false);changed();draw();say('One bar of S1 cutoff recorded.');
    }
 }
 if(live){
    const index=st.bar-live.start;
    if(index>=4){live=null;draw();say('Live replies finished. S2 is back to its saved steps.')}
    else if(live.index!==index){live.index=index;draw()}
 }
 paint();
}
const scriptURL=(...ids)=>URL.createObjectURL(new Blob(ids.map(id=>$('#vt-'+id).textContent+'\n'),{type:'text/javascript'}));
async function buildAudio(){
 if(!ctx){const AC=window.AudioContext||window.webkitAudioContext;if(!AC)throw Error('This browser needs Web Audio.');
   ctx=new AC({latencyHint:'interactive'});analyser=ctx.createAnalyser();analyser.fftSize=2048;wave=new Float32Array(2048);analyser.connect(ctx.destination)}
 await ctx.resume();
 if(processor)return;
 if(ctx.audioWorklet){
   const url=scriptURL('engine','worklet');
   try{
     await ctx.audioWorklet.addModule(url);
     processor=new AudioWorkletNode(ctx,'virtualtribe-031',{numberOfInputs:0,numberOfOutputs:1,outputChannelCount:[2]});
     processor.port.onmessage=e=>receive(e.data);
     processor.onprocessorerror=()=>{stop();say('Audio processing stopped. Save your session and reload.')}
   }catch(e){console.warn('Using compatibility audio.',e)}finally{URL.revokeObjectURL(url)}
 }
 if(!processor){
    core=new VTProcessorCore(ctx.sampleRate);
    processor=ctx.createScriptProcessor(1024,0,2);
    processor.onaudioprocess=e=>core.render(e.outputBuffer.getChannelData(0),e.outputBuffer.getChannelData(1));
 }
 send('load',s,bank);processor.connect(analyser);
 text('#audioState span',Math.round(ctx.sampleRate/100)/10+' kHz');
}
async function ready(action){
 const now=epoch;
 try{await (init ||= buildAudio().finally(()=>init=null));if(epoch===now)action()}
 catch(e){say('Audio unavailable. '+e.message)}
}
function start(action,valid=()=>true){
 if(starting)return;
 starting=true;
 ready(()=>{
   if(!valid())return;
   if(!playing){playing=true;send('start');paint();say('Playing '+slot()+' · Click B or A to switch at the next bar.')}
   if(action)action();
 }).finally(()=>starting=false)
}
function discard(keep=false){
 ideaId++;
 draft=null;live=null;armed=false;capture=null;drag=null;
 send('manual',false);send('cancelOverlay',keep)
}
function stop(reset=false){
 epoch++;waiting=starting=false;discard();pending=-1;state=null;
 if(reset&&playing)send('reset');else{playing=false;send('stop');send('update',s)}
 draw();say(playing?'Restarted at step 1.':'Stopped · Space to play.');
}
function changed(score=false){
 if(score){draft=null;live=null;undo=null;send('cancelOverlay');}
 still=null;dirty=true;saveId++;send('update',s);text('#sessionName',name+' *');
}
function paint(){
 const st=state,at=playing&&st?st.step:-1;
 $('#play').classList.toggle('active',playing);$('#play').setAttribute('aria-pressed',String(playing));
 $('#rec').classList.toggle('armed',armed);text('#rec span',capture?'Writing':armed?'Armed':'Rec');
 $('#land').classList.toggle('queued',!!st?.land);
 text('#clockLabel',playing?(pending>=0?'Next '+(pending?'B':'A'):'Playing'):'Stopped');
 text('#counter',pad((st?.bar>=0?st.bar:0)+1,3)+'.'+pad(Math.max(0,at)+1));
 all('[data-do=slot]').forEach((el,i)=>{el.classList.toggle('active',s.slot===i);el.classList.toggle('queued',pending===i)});
 all('#lamps i').forEach((el,k)=>el.classList.toggle('current',at===k));
 const here=i=>!st||!playing?-1:i===6?at:st.local[i];
 all('.spark').forEach((row,i)=>{const pos=here(i);if(row.dataset.pos!==String(pos)){
   row.dataset.pos=pos;row.querySelector('.here')?.classList.remove('here');if(pos>=0)row.children[pos%16]?.classList.add('here')
 }});
 all('.pad,.positions i').forEach(el=>el.classList.toggle('here',here(part)===Number(el.dataset.v)));
 text('#localpos',here(part)<0?'—':pad(here(part)+1));
 text('#meetStatus',st?.meetPart===part?'Meet in '+st.meetBeats.toFixed(1)+' beats':'Meet kick');
 $('#throw')?.classList.toggle('queued',!!st?.throwing[part]);
 text('#motionStatus',pat().motion&&pat().lane.valid?'S1 · '+Math.round(st?.effective??pat().cutoff):'S1 motion');
}
setInterval(()=>{if(playing&&!waiting){waiting=true;send('status')}},32);
let still;
function scope(time){
 requestAnimationFrame(scope);
 const canvas=$('.scope canvas');if(!canvas||time-lastDraw<40||(!playing&&canvas.dataset.still))return;
 lastDraw=time;
 if(!playing&&!still){
   const v=new VTProcessorCore(48000);v.load(s,bank);v.start();
   still=new Float32Array(4096);v.render(still,new Float32Array(still.length))
 }
 if(playing)analyser.getFloatTimeDomainData(wave);else canvas.dataset.still='1';
 const data=playing?wave:still, g=canvas.getContext('2d'), style=getComputedStyle(document.documentElement);
 const w=canvas.width,h=canvas.height;
 g.clearRect(0,0,w,h);g.fillStyle=style.getPropertyValue('--faint');g.globalAlpha=.4;
 for(let j=0;j<w;j+=w/16)g.fillRect(j,0,1,h);
 for(let j=1;j<4;j++)g.fillRect(0,h*j/4,w,1);
 g.globalAlpha=1;g.strokeStyle=style.getPropertyValue('--mint');g.lineWidth=2;g.beginPath();
 for(let j=0;j<w;j++){const v=data[Math.floor(j*data.length/w)];g.lineTo(j,h/2-clamp(v*(playing?2.8:2.1),-.94,.94)*h/2)}
 g.stroke();
}

const btn=(a,t,v='',on=false,tip='',extra='')=>'<button data-do="'+a+'" data-v="'+v+'" class="'+(on===true?'active':on||'')+'" '+(tip?'title="'+tip+'" aria-label="'+tip+'" ':'')+extra+'>'+t+'</button>';
const group=(a,arr,id)=>'<div class="together">'+arr.map((t,i)=>btn(a,t,i,id===i)).join('')+'</div>';
const line=(a,b)=>'<div class="editline">'+a+b+'</div>', grid=(...items)=>'<div class="grid'+items.length+'">'+items.join('')+'</div>';
function control(title,obj,k,lo=0,hi=127,fmt=String,shape='field',change='param',inc=1){
 const id=knobs.push({title,obj,k,lo,hi,fmt,change,inc})-1,v=obj[k];
 const att=' data-ctrl="'+id+'" title="'+title+' · Drag vertically or use the arrow keys"';
 const knob=shape.startsWith('dial')?'<div class="knob" '+att+' style="--deg:'+((v-lo)/(hi-lo)*280)+'deg;--arc:var(--'+(shape==='dial2'?'amber':'mint')+')"><div class="face"></div><i></i></div>':'';
 const box='<div class="num">'+btn('less','−',id,false,'Lower '+title)+'<span class="readout" role="slider" aria-label="'+title+'" tabindex="0" aria-valuemin="'+lo+'" aria-valuemax="'+hi+'" aria-valuenow="'+v+'" aria-valuetext="'+fmt(v)+'"'+att+'>'+fmt(v)+'</span>'+btn('more','+',id,false,'Raise '+title)+'</div>';
 return shape==='bare'?box:'<div class="param"><label>'+title+'</label>'+knob+box+'</div>'
}
const dial=(label,o,k,min=0,max=127,global=false)=>control(label,o,k,min,max,String,global?'dial2':'dial');
function partRow(p,i){
 const ac=i===6,colour=synth(i)?'mint':ac?'dim':'amber';
 const start=i===part?page*16:0;
 const spark='<span class="spark">'+seq(16,j=>'<i class="'+(j+start>=len(i)?'ghost':p.steps[i][j+start]?'on':'')+'"></i>')+'</span>';
 let title='<div class="part">'+btn('hit',codes[i],i,'partId',drum(i)?'Play '+names[i]:'Select '+names[i])+btn('part','<span class="partname">'+names[i]+'</span>'+spark+'<span class="length">'+pad(len(i))+'</span>',i,'cellName','Select '+label(i))+'</div>';
 if(ac)title+=control('Accent strength',p,'strength',0,127,String,'bare')+'<div class="dual"><span>Roll</span>'+control('Roll type',p,'rollType',2,4,v=>'×'+v,'bare')+'</div>';
 else title+=control(names[i]+' level',p.level,i,0,127,String,'bare')+btn('mute','M',i,s.mute[i]?'muted':'','Mute '+names[i])+(synth(i)?'<span class="dual">Synth '+(i===3?1:2)+'</span>':btn('roll','R',i,!!p.roll[i],'Roll '+names[i])+btn('accent','A',i,!!p.accent[i],'Accent '+names[i]));
 return '<div class="row '+(ac?'accent ':'')+(i===part?'selected':'')+'" style="--track:var(--'+colour+')">'+title+'</div>';
}
const titlePart=()=>'<span class="panelTitle">'+label(part)+'</span>';
const small=t=>'<span class="micro">'+t+'</span>',hint=t=>'<div class="helper">'+t+'</div>';
const panel=(title,desc)=>line(titlePart(),small(title))+hint(desc);
function mix(p,a){
 const osc='<div class="scope"><canvas width="600" height="100" aria-label="Master waveform"></canvas></div>';
 let controls;
 if(synth(part))controls=dial('Cutoff',p,key('cutoff'))+dial('Resonance',p,key('resonance'))+dial('Drive',p,key('drive'));
 else if(part===6)controls=dial('Strength',p,'strength')+dial('Roll',p,'rollType',2,4)+dial('Kick body',p,'kickBody');
 else controls=dial('Level',p.level,part)+(part===0?dial('Body',p,'kickBody'):dial('FX depth',a,'amount'))+dial('Delay',a,'delay');
 const motion='<span id="motionStatus" class="micro">S1 motion</span>'+['Off','Smooth','Hold'].map((t,i)=>btn('motion',t,i,p.motion===i)).join('')+btn('clear','Clear','','','Clear S1 cutoff recording',p.lane.valid?'':'disabled');
 const tools=part===3?motion:part===5?small('S2 · Synth 2')+btn('tab','Edit notes',1)+btn('tab','Answer fill',4):part===6?small('Drum accents')+btn('tab','Accent guide',7):small('Drum voice')+btn('tab','Sound',2)+btn('tab','Effects',3)+btn('hit','Play hit',part);
 return line(titlePart(),osc)+'<div class="dialrow">'+controls+dial('Tube',s,'tube',0,100,true)+dial('Trim dB',s,'trim',-60,0,true)+'</div><div class="motion">'+tools+'</div>';
}
function track(p){
 if(part===6)return panel('16 steps','Accent follows the master clock. Enable A on each drum you want it to affect. Bright pads give those hits extra weight.')+control('Strength',p,'strength')+btn('tab','Back to Mix',0);
 return line(titlePart(),small('Step <b id="localpos">—</b> / '+len()))+
 '<div class="inline">'+control('Length',p.length,part,1,64,String,'field','length')+btn('mode','Set end','End',mode==='End','Choose the last step on any page')+btn('mode','Pin steps','Pin',mode==='Pin')+'</div>'+
 group('division',divisions,p.division[part])+
 '<div class="positions">'+seq(64,i=>'<i data-v="'+i+'" class="'+(i>=len()?'out':p.steps[part][i]?'on':'')+'"></i>')+'</div>'+
 hint(mode==='End'?'Choose page 1–4, then tap the last step. Hidden steps are preserved.':mode==='Pin'?'Tap a step to protect it during fills. Tap again to unpin.':'Length and division belong to '+codes[part]+'. BPM is shared by all parts. Changes land at the next local loop.')+btn('mode',mode==='Tap'?'Edit individual steps':'Return to triggers',mode==='Tap'?'Edit':'Tap');
}
function sound(p,a){
 if(!drum(part))return part===6?track(p):panel('Synth voice',codes[part]+' has its own cutoff, resonance and drive. Select Edit to change the pitch and duration of each note. WAV sources are available on the four drum parts.')+
 '<div class="dialrow">'+['cutoff','resonance','drive'].map(k=>dial(k[0].toUpperCase()+k.slice(1),p,key(k))).join('')+'</div>'+btn('mode','Edit notes','Edit',mode==='Edit');
 const choices=sounds.concat(bank.map((o,i)=>o?'U'+pad(i+1)+' · '+o.name:null));
 return line(titlePart(),small(bank.filter(Boolean).length+' / 32 samples'))+
 '<div class="inline"><div class="select" style="flex:2"><select id="source" aria-label="Drum source">'+choices.map((t,i)=>t||a.source===i?'<option value="'+i+'" '+(i===a.source?'selected':'')+'>'+esc(t||'Missing sample')+'</option>':'').join('')+'</select></div>'+btn('import','Import WAV')+'</div>'+
 (a.source===0?hint('Model uses the built-in synthesized drum. Choose a sample to edit pitch, start, end, fade and gain.'):grid(control('Pitch',a,'pitch',-24,24),control('Start %',a,'first',0,a.last-1,decimal),control('End %',a,'last',a.first+1,1000,decimal),control('Fade ms',a,'fade',0,50),control('Gain',a,'gain')))+
 '<div class="inline">'+btn('hit','Play hit',part,'primary')+(a.source?btn('listen','Raw audio')+btn('release','Stop raw'):'')+'</div>'+hint('WAV up to 8 seconds. Imported sounds stay on your device and travel with saved sessions.');
}
function effects(p,a){
 if(part===6)return track(p);
 return line(titlePart(),small('Insert & sends'))+group('insert',['Off','Filter','Saturate'],a.insert)+
 grid(control('Amount',a,'amount'),control('Delay',a,'delay'),control('Room',a,'room'),control('Time',p,'delaySteps',1,8,v=>v+'/16'),control('Size',p,'size'))+
 hint('Delay time and room size are shared. Throw sends one hit to delay. Meet waits for the selected step and kick to coincide.')+
 '<div class="inline">'+btn('throw','Throw next hit','','','One-shot delay send','id="throw"')+(part!==0?btn('meet','Meet kick','','','Throw selected step with the kick','id="meetStatus"'):'')+'</div>';
}
function newReq(m=0,i=part){
 const source=m===3?(i===3?5:3):i, n=len(i), mid=Math.floor(n/2);
 return {mode:m,part:i,source,first:0,last:m===3?len(source)-1:Math.max(0,mid-1),from:m===3?0:mid,to:n-1,count:3,spacing:2,low:36,high:64,landing:0,seed:1,variation:0,replace:false,gen};
}
function fillPanel(){
 if(part===6)return track(pat());
 req ||= newReq();const r=req;
 const num=(t,k,min,max,fmt=String)=>control(t,r,k,min,max,fmt,'field','request');
 return line(titlePart(),small(r.mode===3?codes[r.source]+' → '+codes[part]+' / Reply':gen?'GEN · Proposal':'Manual · Copy'))+group('fillMode',fills,r.mode)+
 grid(num('Read', 'first',0,r.last,plus),num('Through','last',r.first,len(r.source)-1,plus),num('Write','from',0,r.to,plus),num('Through','to',r.from,len()-1,plus))+
 (r.mode===0?hint('Copy the read range into the write range. Pins lock steps. Keep commits a preview.'):
 grid(num('Hits','count',0,64),num('Gap','spacing',1,64),num('Seed','seed',0,9999),num('Variation','variation',0,2,plus)))+
 '<div class="inline">'+btn('replace',r.replace?'Replace':'Gaps only','',r.replace,'Replace existing hits or only fill gaps')+btn('preview',draft?'Replay':'Preview','','primary')+btn('keep','Keep','','','',''+(draft?'':'disabled'))+btn('cancel','Cancel','','','',draft?'':'disabled')+btn('undo','Undo','','','',undo?'':'disabled')+'</div>'+
 (r.mode?line(btn('ranges','Pitch & landing'),btn('lesson','How fills work',2)):'');
}
function livePanel(){
 return line('<span class="panelTitle">S1 → S2</span>',small(gen?'GEN · Live':'Manual'))+
 '<strong>'+(live?live.index<0?'Listening to S1…':'Reply '+(live.index+1)+' of 4':'Four bars of call and response')+'</strong>'+
 hint('Start a groove with notes on S1. Both synths need 16 steps at 1/16. Enable GEN, then start Live. S2 plays temporary answers after a full bar of listening.')+
 hint('Freeze keeps the current reply. Stop Live returns to the original S2 part. Pinned steps stay protected.')+
 '<div class="inline">'+(!gen?btn('gen','Enable GEN'):'')+btn('live',live?'Stop Live':'Start Live','','primary')+btn('freeze','Freeze reply','','','',live?.index>=0?'':'disabled')+btn('undo','Undo','','','',undo?'':'disabled')+'</div>';
}

function pads(p){
 const idea=draft?.row||live?.rows[live.index],n=len();
 const edit=mode==='Edit'&&synth(part);
 const modeButtons=['Tap','Edit'].map(m=>btn('mode',m==='Tap'?'Trigger':m,m,mode===m)).join('')+(!['Tap','Edit'].includes(mode)?btn('mode',mode,mode,true):'');
 $('#strip').innerHTML='<div class="seqTitle"><span class="partId">'+codes[part]+'</span><b>'+names[part]+'</b><span class="meta">'+n+' steps · '+divisions[p.division[part]??0]+'</span></div><div class="seqMode">'+modeButtons+'</div><div class="seqTools">'+
 (edit?small(pad(step+1))+control('Note',p[key('note')],step,24,72,midi,'field','score')+control('Gate',p[key('gate')],step,1,64,String,'field','score'):mode==='Edit'?btn('stepToggle','Step '+pad(step+1)+' · '+(p.steps[part][step]?'On':'Off'),step,!!p.steps[part][step]):'')+
 '</div><div class="pages">'+seq(4,i=>btn('page','P'+(i+1),i,i===page,'Page '+(i+1),part===6&&i?'disabled':''))+'</div>';
 $('#pads').innerHTML=seq(4,b=>'<div class="bank4">'+seq(4,j=>{
  const i=16*page+4*b+j,pitched=synth(part),on=idea?idea.hit[i]:p.steps[part][i];
  const note=pitched?(idea?idea.note[i]:p[key('note')][i]):0;
  let different=idea&&(on!==p.steps[part][i]||on&&pitched&&note!==p[key('note')][i]);
  const classes=['pad',on&&i<n?'on':'',mode==='Edit'&&step===i?'focus':'',different?'proposed':'',p.pin[part]?.[i]?'pinned':''].join(' ');
  return btn('pad','<b>'+pad(i+1)+'</b><span>'+(i>=n?'':on?(pitched?midi(note):'●'):'·')+'</span>',i,classes,'Step '+(i+1)+' '+names[part]+(on?' on':' off'),'aria-pressed="'+!!on+'" '+(i>=n&&mode!=='End'?'disabled':''));
 })+'</div>');
}
function draw(){
 const p=pat();knobs=[];
 step=clamp(step,0,len()-1);
 text('#sessionName',name+(dirty?' *':''));
 $('#gen').classList.toggle('hot',gen);$('#gen').setAttribute('aria-pressed',String(gen));text('#gen span',gen?'GEN':'Manual');
 $('#tempo').innerHTML=control('BPM',s,'tempo',200,3000,decimal,'field','param',10);
 $('#mixer').innerHTML='<div class="mheader"><span>Part</span><span>Level</span><span>Mute</span><span>Roll</span><span>Acc</span></div>'+seq(7,i=>partRow(p,i));
 $('#tabs').innerHTML=tabs.map((t,i)=>btn('tab',t,i,i===view)).join('');
 $('#edit').innerHTML=[mix,track,sound,effects,fillPanel,livePanel][view](p,p.sound[part]);
 pads(p);paint()
}
function adjust(c,value){
 const v=clamp(Math.round(value),c.lo,c.hi);if(c.obj[c.k]===v)return;
 c.obj[c.k]=v;
 if(c.change==='request'){cancelDraft();draw();return}
 if(c.change==='length'){req=null;page=Math.floor((v-1)/16)}
 if(c.obj===pat()&&c.k==='cutoff'&&armed&&state&&state.bar>=0){
    if(!capture)capture={origin:state.bar+state.progress,points:[],next:0};
    send('manual',true);
 }
 changed(c.change==='length'||c.change==='score');draw()
}
function resetEditor(){
 mode='Tap';step=page=0;req=draft=undo=live=null;drag=null
}
function cancelDraft(){
 ideaId++;
 if(draft||live)send('cancelOverlay');draft=live=null
}
function select(i){
 if(part===i)return;
 cancelDraft();part=i;resetEditor();if(view===5)view=0;
 if(part===6&&view!==1)view=0;
 say(synth(i)?label(i)+' selected. Track sets length. Edit selects notes.':label(i)+' selected. Tap the pads to edit hits.');
}
function switchTab(i){
 if(i===7)return lesson(4);
 if(view!==i)cancelDraft();
 if(i===5)select(5);
 if(i===4&&part!==6&&view!==4)req=newReq(part===5?3:0);
 if(mode==='Pin'||mode==='End')mode='Tap';view=i
}
function audition(){
 if(armed)return say('Finish the recording first.');
 if(pending>=0||state?.land)return say('Wait until the next pattern or alignment.');
 const res=VTFill.make(pat(),{...req,gen});
 if(!res.ok)return say(res.message);
 const target=part, stamp=saveId,token=++ideaId,needsGen=req.mode!==0;
 start(()=>{
   draft=res;send('audition',part,res.row);page=Math.floor(req.from/16);draw();
   say(res.message+' · Hear one local loop. Choose Keep or Cancel.');
 },()=>token===ideaId&&(!needsGen||gen)&&target===part&&view===4&&stamp===saveId&&!armed&&pending<0)
}
function keep(row){
 if(!row)return;
 const before=VTFill.row(pat(),part);
 send('cancelOverlay',true);draft=live=null;VTFill.apply(pat(),part,row);changed();undo=before;
 say('Kept '+codes[part]+'. Undo restores the previous row.')
}
function startLive(){
 if(live){cancelDraft();return}
 if(armed)return say('Finish the recording first.');
 if(!gen)return say('Enable GEN first.');
 if(!playing||!state||state.bar<0)return say('Press Play first, then Start Live.');
 if(pending>=0||state.land)return say('Wait until the next downbeat.');
 if([3,5].some(i=>s.mute[i]||len(i)!==16||pat().division[i]!==0||state.activeLength[i]!==16||state.activeDivision[i]!==0))return say('Set S1 and S2 to 16 steps at 1/16 and unmute both.');
 if(!pat().steps[3].slice(0,16).some(Boolean))return say('Add a call on S1 first.');
 const start=state.bar+2,rows=[];
 for(let i=0;i<4;i++){
   const r=VTFill.make(pat(),{...newReq(3,5),seed:i+1,variation:i%3});
   if(!r.ok)return say(r.message);
   rows.push(r.row);
 }
 live={start,rows,index:-2};
 rows.forEach((row,i)=>send('overlay',5,row,start+i,start+i+1));
 say('Live · Listening, then four temporary S2 replies.')
}
function record(){
 if(armed){armed=false;capture=null;send('manual',false);say('Recording cancelled.');draw();return}
 if(pending>=0||live||draft)return say('Finish the temporary idea or switch first.');
 select(3);view=0;armed=true;
 say('S1 armed. Press Play, then move Cutoff to record one bar.');draw()
}
function act(a,v,raw,el){
 const p=pat(),snd=p.sound[part];
 switch(a){
  case 'less':case 'more':{const k=knobs[v];adjust(k,k.obj[k.k]+(a==='less'?-1:1)*k.inc);return}
  case 'play':if(playing)stop();else start();return;
  case 'stop':return stop();
  case 'reset':return stop(true);
  case 'rec':return record();
  case 'slot':
    if(!playing&&v===s.slot)return;
    discard();req=null;
    if(playing){pending=pending===v||s.slot===v?-1:v;send('queue',pending);say(pending<0?'Pattern queue cleared.':'Switching at the next bar.')}
    else {s.slot=v;resetEditor();changed()}
    break;
  case 'land':if(!playing)return say('Start playback to align all tracks on the next bar.');cancelDraft();send('land');break;
  case 'gen':cancelDraft();gen=!gen;say(gen?'GEN enabled · Preview a fill or start Live.':'Manual · Generation off. Repeat is available.');break;
  case 'part':case 'hit':
    select(v);if(a==='hit'&&drum(v))ready(()=>send('preview',v));break;
  case 'tab':switchTab(v);break;
  case 'mute':if(live&&synth(v))cancelDraft();s.mute[v]^=1;changed();break;
  case 'roll':case 'accent':p[a][v]^=1;changed();break;
  case 'motion':p.motion=v;changed();if(v&&!p.lane.valid)say('Press Rec and sweep S1 cutoff during playback to record motion.');break;
  case 'clear':capture=null;armed=false;send('manual',false);p.lane.valid=p.motion=0;changed();break;
  case 'page':page=v;break;
  case 'mode':mode=mode===raw?'Tap':raw;
    if(mode==='Edit'){step=Math.min(len()-1,page*16);say('Tap a step to select it. Use Trigger to turn notes on and off.')}
    if(mode==='End')say('Choose page 1–4, then tap the final step.');
    break;
  case 'stepToggle':case 'pad':
    if(a==='pad'&&mode==='End'){p.length[part]=v+1;req=null;mode='Tap';changed(true)}
    else if(a==='pad'&&mode==='Pin'&&part!==6){p.pin[part][v]^=1;changed(true)}
    else if(v<len()){
      step=v;
      if(a==='stepToggle'||mode==='Tap'){p.steps[part][v]^=1;changed(true)}
    }break;
  case 'division':p.division[part]=v;changed(true);break;
  case 'import':$('#sampleFile').click();return;
  case 'listen':{const source=snd.source;ready(()=>send('listen',source));return}
  case 'release':send('listen',0);return;
  case 'insert':snd.insert=v;changed();break;
  case 'throw':if(!playing)return say('Start playback before arming a delay throw.');send('throwHit',part,!state?.throwing[part]);break;
  case 'meet':if(!playing)return say('Start playback, then select a step with Edit.');send('meet',part,step,state?.meetPart===part?0:16);break;
  case 'fillMode':cancelDraft();req=newReq(v);if(v&&!gen)say('Select Manual at the top to enable GEN.');break;
  case 'replace':req.replace=!req.replace;cancelDraft();break;
  case 'preview':return audition();
  case 'keep':keep(draft?.row);break;
  case 'cancel':cancelDraft();say('Proposal discarded.');break;
  case 'undo':if(undo){VTFill.apply(p,part,undo);changed(true);say('Previous row restored.')}break;
  case 'live':startLive();break;
  case 'freeze':if(live)keep(live.rows[live.index]);break;
  default:return menuAct(a,v,el);
 }
 draw();
}
document.addEventListener('click',e=>{
 const el=e.target.closest('button[data-do]');
 if(el&&!el.disabled){try{act(el.dataset.do,+el.dataset.v,el.dataset.v,el)}catch(error){msg(error)}}
});
document.addEventListener('pointerdown',e=>{
 const el=e.target.closest('[data-ctrl]');if(!el||e.button!==0)return;
 e.preventDefault();const c=knobs[+el.dataset.ctrl];drag={c,y:e.clientY,value:c.obj[c.k],pointer:e.pointerId};
 if(c.k==='cutoff')send('manual',true)
});
window.addEventListener('pointermove',e=>{
 if(drag&&drag.pointer===e.pointerId){
   const {c,y,value}=drag;
   adjust(c,value+(y-e.clientY)*(e.shiftKey ? .2 : c.inc)*Math.min(1,(c.hi-c.lo)/100));
 }
});
function release(){if(drag?.c.k==='cutoff'&&!capture)send('manual',false);drag=null}
for(const event of ['pointerup','pointercancel','blur'])window.addEventListener(event,release);
document.addEventListener('wheel',e=>{
 const el=e.target.closest('[data-ctrl]');if(!el||!e.deltaY)return;
 e.preventDefault();const c=knobs[+el.dataset.ctrl];adjust(c,c.obj[c.k]-Math.sign(e.deltaY)*(e.shiftKey?1:c.inc))
},{passive:false});

const modal=$('#modal'),themeNames=['After 16','Ion Blue','Ion Blue Dark','Rhythm','Rhythm Dark','Cult of 23','Cult of 23 Dark'];
const palettes=[["#0c1622","#142536","#0c1c2a","#1a3145","#31495e","#dcecf4","#a4bdd0","#6cf1cb","#ffb16d","#f1f8fc","#405d70","#ff8070"],["#98aebf","#e0edf7","#f8fcff","#d4e4f2","#bfdbf1","#143d72","#355378","#094ea9","#b0283d","#0f2743","#7595b0","#a21c3b"],["#081330","#102756","#081736","#193464","#284374","#deeeff","#b4caeb","#56dcff","#ff957e","#f8fbff","#516c95","#ff9697"],["#9d978c","#eae5da","#fffdf7","#e4ddce","#d4cec2","#242322","#544e43","#a53708","#8c2131","#1c1c1b","#938d83","#9d1727"],["#10100f","#232323","#161616","#2e2e2d","#424241","#fff2da","#cac5b9","#ff8748","#ffdc61","#fff7ee","#696866","#ff8c81"],["#8b8b88","#f1f1ec","#ffffff","#e6e6e2","#d7d7d2","#161616","#484846","#141412","#b21238","#121211","#858582","#b21238"],["#030303","#111112","#050505","#1c1c1d","#333336","#edeee9","#c7c8c0","#dbff4d","#ff789b","#f8f8f5","#63645f","#ff718e"]];
let theme=0,worker,taskUrl,glitches=[];
function finish(id){
 const light=[1,3,5].includes(id),css=document.documentElement.style;
 theme=id;css.colorScheme=light?'light':'dark';
 'bg plate well field key pale dim mint amber white faint red'.split(' ').forEach((k,i)=>{
   if(!id)css.removeProperty('--'+k);else css.setProperty('--'+k,palettes[id][i])
 });
 css.setProperty('--ink',light?'#fff':'#071414');
 try{localStorage.setItem('vt-theme',String(theme))}catch{}
 draw()
}
const lessons=[
 ['Your first groove','Start with After 16 and press Play. Lit pads are hits. Select Kick and tap a pad to add or remove a beat.','Click M on a part to mute it. Click the part code to play a drum. A and B at the top are two full patterns. While playing, switching waits for the next bar.','Drag a knob or a number up and down. Shift gives finer control. Turn Trim down before turning Tube up.'],
 ['S1 and S2','Select the Bass row marked S1. It has its own notes, cutoff, resonance and drive. Select Answer marked S2 for a second, independent synth. Switching rows leaves both sounding.','Choose Track to change the selected row’s length. BPM at the top belongs to the whole session. A and B each remember separate lengths.','Click Edit below the mixer. Touch a lit pad, then adjust Note and Gate. Four gate units last one step. Switch to Trigger to turn steps on or off. Rec captures one bar of S1 cutoff only.'],
 ['Repeat, Random, Continue and Answer','Select S2, then Fill. Answer reads S1 and looks for spaces in its rhythm. The Write range limits where the reply may go. Gaps only protects existing hits.','Press Manual to enable GEN. Preview plays a temporary version once. Try another seed, then Keep or Cancel. Undo restores the previous kept row before further score edits.','Repeat copies the Read range. Random places hits with a minimum gap. Continue follows the rhythm and note contour you entered. Pin important steps on Track first.'],
 ['Clocks and alignment','Choose Open Hat and open Track. Shorten it to 15 steps, then listen as the hat moves against the kick. Changing division also changes its speed.','For a longer phrase, use Set end, choose P2 and tap step 24. A shorter loop hides later notes without erasing them.','Land restarts all rows together on the next bar. A and B are separate patterns.'],
 ['Drums, sound and effects','Enable A beside a drum and select Accent. Turn on the accent steps where you want extra weight. R repeats hits at the shared Roll rate.','Select a drum. Sound offers factory samples and local WAV import. Play hit previews the processed drum. Raw audio plays the original sample.','FX sets a per-part insert and two sends. Throw adds delay on the next hit. Edit a sounding step and choose Meet kick to wait for the next shared hit.'],
 ['Live replies','Play a pattern with notes on S1. Check that S1 and S2 each have 16 steps at 1/16 and both are audible.','Enable GEN, choose Live and start. After listening for one complete bar, S2 plays four reply bars. No notes change permanently on their own.','Freeze keeps the reply you hear. Stop Live or switch to Manual to discard it. Save downloads a Windows-compatible session with both patterns.'],
 ['Keyboard and files','Space plays or stops. Escape stops and closes menus. F10 opens the menu. F1 opens these lessons. M marks an audio glitch.','Ctrl+N opens presets, Ctrl+O opens a session and Ctrl+S downloads a copy. Ctrl+E opens Export. Your browser may reserve some shortcuts.','Drag a session here to open it. To import a WAV, first select a drum. The browser only stores theme preferences automatically. Download a session to keep your work.']
];
function dialog(title,html,actions=''){
 modal.innerHTML=line('<h2 id="modalHeading">'+title+'</h2>',btn('close','×','','','Close'))+html+'<div role="status" class="status"></div><div class="dialogfoot">'+actions+'</div>';
 if(!modal.open)modal.showModal();modal.scrollTop=0
}
const option=(a,t,d='',v='',tip='',decoration='',cls='')=>btn(a,decoration+'<span><strong>'+t+'</strong>'+d+'</span>'+(tip?'<sup>'+tip+'</sup>':''),v,'option '+cls);
const list=(...options)=>'<div class="list">'+options.join('')+'</div>';
const back=()=>btn('menu','Menu');
function lesson(i){dialog(lessons[i][0],'<ol>'+lessons[i].slice(1).map(l=>'<li>'+l+'</li>').join('')+'</ol>',btn('tutorial','All lessons')+btn('close','Try it','','primary'))}
const fileSafe=x=>x.replace(/[\\/:*?"<>|\x00-\x1f]/g,'-').trim().slice(0,100)||'Virtualtribe';
function download(bytes,filename,mime='application/octet-stream'){
 const url=URL.createObjectURL(new Blob([bytes],{type:mime})),link=document.createElement('a');
 link.href=url;link.download=filename;document.body.append(link);link.click();link.remove();setTimeout(()=>URL.revokeObjectURL(url),60000)
}
function replaceSession(next,newName){
 if((dirty||playing||draft||live)&&!confirm('Stop and open '+newName+'? Any unsaved changes will be lost.'))return;
 stop();still=null;s=next.session;bank=next.bank;name=newName;dirty=gen=false;saveId++;part=3;view=0;resetEditor();glitches=[];send('load',s,bank);modal.close();draw();say(name+' ready. Press Play to listen.');
}
async function readFile(file,sample){
 if(!file)return;
 const target=part,rev=saveId;
 try{
   if(file.size>(sample?16:48)*1024*1024)throw Error('File exceeds the '+(sample?16:48)+' MB limit.');
   const bytes=await file.arrayBuffer();
   if(saveId!==rev||sample&&part!==target)throw Error('The session changed. Choose the file again.');
   if(!sample){replaceSession(VTSessions.decode(bytes),file.name.replace(/\.emxstudy$/i,''));return}
   if(!drum(target))throw Error('Select a drum first.');
   const index=bank.indexOf(null);if(index<0)throw Error('Sample bank full. Save and reopen to remove unused imports.');
   const asset=VTSessions.importWav(bytes,file.name);
   bank[index]=asset;send('bind',index+13,asset);source(index+13);say('Imported '+file.name+' on '+names[part]+'.')
 }catch(e){if(modal.open)text('dialog .status',e.message);else msg(e)}
}
function source(i){const a=pat().sound[part];a.source=i;a.first=0;a.last=1000;send('listen',0);changed();draw()}
function endJob(){worker?.terminate();worker=null;if(taskUrl)URL.revokeObjectURL(taskUrl);taskUrl=null;}
function exportFile(){
 const kind=$('#kind').value,bars=+$('#bars').value,tail=$('#tail').checked;
 if(worker)return;
 if(kind==='stems'&&bars*2400/s.tempo>92)return text('dialog .status','Choose fewer bars at this tempo to reduce memory use.');
 const base=fileSafe(name)+'-'+(kind==='kit'?'Sample-set':slot()+'-'+kind);
 taskUrl=scriptURL('engine','session','export');worker=new Worker(taskUrl);
 const job=worker;
 dialog('Exporting '+kind,'<p>Rendering audio on this device. Closing this window cancels the export.</p>',btn('close','Cancel'));
 worker.onerror=e=>{endJob();text('.status',e.message||'This browser blocked the export worker.')};
 worker.onmessage=({data})=>{
   if(worker!==job)return;
   if(data.progress){text('dialog .status',data.progress);return}
   endJob();if(data.error)return text('dialog .status',data.error);
   download(data.bytes,base+(kind==='mix'?'.wav':'.zip'),kind==='mix'?'audio/wav':'application/zip');modal.close();say('Export ready · Check your downloads.')
 };
 worker.postMessage({kind,bars,tail,session:s,bank})
}
function mark(){
 if(!playing)return say('Start playback before marking an audio glitch.');
 glitches.push({time:new Date().toISOString(),tempo:s.tempo/10,pattern:slot(),bar:state?.bar+1,step:state?.step+1,rate:ctx.sampleRate,context:ctx.state,t:ctx.currentTime,baseLatency:ctx.baseLatency,outputLatency:ctx.outputLatency});
 say('Marked audio glitch '+glitches.length+'. Download marks from Audio.')
}
function menuAct(a,v){
 if(worker&&a!=='close')return;
 try{
 switch(a){
  case 'menu':return dialog('Virtualtribe',list(option('session','Session','New, open or save a session'),option('export','Export','Stereo mix, stems or sample set','','Ctrl E'),option('audio','Audio','Output and glitch markers'),option('theme','Device themes',themeNames[theme]),option('tutorial','Tutorials','Playing, fills and keyboard shortcuts','','F1')),'<a href="https://github.com/Cult-of-23/emx-study" target="_blank" rel="noopener noreferrer">0.3.1 Web · Source &amp; AGPLv3</a>');
  case 'session':return dialog('Session',list(option('new','New session','Empty or one of three presets','','Ctrl N'),option('open','Open session','Choose an .emxstudy file','','Ctrl O'),option('save','Save session','Download both patterns and assigned samples','','Ctrl S'))+'<p>Save a copy before closing this page. Downloads leave your original file untouched.</p>',back());
  case 'new':return dialog('New session',list(option('preset','Empty project','Start with a blank grid',3),...presets.slice(0,3).map((t,i)=>option('preset',t,(VTSessions.preset(i).tempo/10)+' BPM · '+['Start with a full groove','Try call and reply','Explore independent clocks'][i],i))),btn('session','Back'));
  case 'preset':return replaceSession({session:VTSessions.preset(v),bank:Array(32).fill(null)},presets[v]);
  case 'open':$('#openFile').click();return;
  case 'save':return dialog('Save session','<label>Session name<input id="filename" maxlength="100" value="'+esc(name)+'"></label><p>Includes patterns A and B, kept steps and assigned samples. Save the .emxstudy file to use it on Windows or in the browser.</p>',btn('close','Cancel')+btn('download','Download','','primary'));
  case 'download':{
   const next=fileSafe($('#filename').value.replace(/\.emxstudy$/i,''));
   download(VTSessions.encode(s,bank),next+'.emxstudy');savedCopy={name:next,rev:saveId};
   return dialog('Check your downloads','<p>Did <strong>'+esc(next)+'.emxstudy</strong> arrive? Confirm to mark this version saved. Closing keeps your unsaved changes protected.</p>',btn('save','Try again')+btn('confirmSave','I have the file','','primary'));
  }
  case 'confirmSave':{
    if(savedCopy&&savedCopy.rev===saveId){name=savedCopy.name;dirty=false;say('Download confirmed.')}
    else say('You have newer edits. Save again to include them.');
    savedCopy=null;modal.close();draw();return
  }
  case 'export':return dialog('Export audio','<p>Pattern '+slot()+' · 48 kHz stereo · 24-bit WAV</p><div class="inline"><label class="select">Format<select id="kind"><option value="mix">Stereo mix</option><option value="stems">Six stems · ZIP</option><option value="kit">Sample set · ZIP</option></select></label><label class="select">Bars<select id="bars">'+[1,2,4,8,16].map(k=>'<option '+(k===4?'selected':'')+'>'+k+'</option>').join('')+'</select></label></div><p><label><input id="tail" type="checkbox" checked> Include 2 seconds of decay</label></p><p id="exportHint">The mix respects mutes. Only kept steps are rendered.</p>',back()+btn('render','Export','','primary','Download export',draft||live||capture?'disabled':''))||((draft||live||capture)&&text('.status','Finish the recording or temporary idea first.'));
  case 'render':return exportFile();
  case 'audio':return dialog('Audio','<p>'+(ctx?ctx.sampleRate+' Hz · '+(core?'Compatibility mode':'AudioWorklet')+' · '+ctx.state:'Press Play to start the audio engine.')+'</p><p>The browser uses your system output. Select your headphones or interface in your device settings.</p><p>Hear crackling? Press M during playback. Each marker records the bar, step and available timing information. No audio is recorded.</p>',back()+btn('report','Download marks ('+glitches.length+')','','','',glitches.length?'':'disabled')+btn('close','Done','','primary'));
  case 'report':download(JSON.stringify(glitches,null,2),'Virtualtribe-marks.json','application/json');return;
  case 'theme':return dialog('Device themes',list(...themeNames.map((t,i)=>option('finish',t,'',i,i===theme?'✓':'','<i class="swatch" style="background:linear-gradient(120deg,'+palettes[i][1]+' 50%,'+palettes[i][7]+' 50%)"></i>',theme===i?'selected':''))),back());
  case 'finish':finish(v);modal.close();return;
  case 'tutorial':return dialog('Tutorials',list(...lessons.map(([t],i)=>option('lesson',pad(i+1)+' · '+t,'',i))),back());
  case 'lesson':return lesson(v);
  case 'ranges':return dialog('Fill notes','<p>Set the allowed pitch range. Continue can end on a chosen MIDI note. Use 0 for automatic landing.</p>'+grid(...['low','high','landing'].map((k,i)=>'<label>'+['Low','High','Landing'][i]+'<input type="number" id="'+k+'" min="'+(i===2?0:24)+'" max="72" value="'+req[k]+'"></label>')),btn('close','Cancel')+btn('setRanges','Apply','','primary'));
  case 'setRanges':{
    const [l,h,t]=['low','high','landing'].map(k=>$('#'+k).valueAsNumber);
    if(![l,h,t].every(Number.isInteger)||l<24||l>h||h>72||t!==0&&(t<24||t>72))return text('dialog .status','Choose a valid range from 24 to 72.');
    Object.assign(req,{low:l,high:h,landing:t});cancelDraft();draw();modal.close();return
  }
  case 'close':modal.close();return
 }
 }catch(e){if(modal.open)text('dialog .status',e.message);else msg(e)}
}
modal.addEventListener('close',endJob);
modal.addEventListener('click',e=>{if(e.target===modal){const r=modal.getBoundingClientRect();if(e.clientX<r.left||e.clientX>r.right||e.clientY<r.top||e.clientY>r.bottom)modal.close()}});
document.addEventListener('change',e=>{
 const el=e.target;
 if(el.id==='source')source(+el.value);
 if(el.id==='openFile'||el.id==='sampleFile'){readFile(el.files[0],el.id==='sampleFile');el.value=''}
 if(el.id==='kind'){
    $('#bars').disabled=$('#tail').disabled=el.value==='kit';text('#exportHint',el.value==='kit'?'All eight A/B drum hits, assigned imports and a sound map. Includes inserts without sends.':el.value==='stems'?'All parts rendered separately, even muted parts. Shared effects can sound different when summed.':'The mix respects mutes. Only kept steps are rendered.')
 }
});
document.addEventListener('keydown',e=>{
 if(e.key==='Escape'){e.preventDefault();modal.close();stop();return}
 if(e.target.matches('input,select'))return;
 const id=e.target.dataset.ctrl;
 if(id&&e.key.startsWith('Arrow')){
   e.preventDefault();const c=knobs[+id];adjust(c,c.obj[c.k]+(['ArrowUp','ArrowRight'].includes(e.key)?1:-1)*(e.shiftKey?1:c.inc));$('.readout[data-ctrl="'+id+'"]')?.focus();return
 }
 if(e.repeat||e.altKey)return;
 const mod=e.ctrlKey||e.metaKey,k=e.key.toLowerCase();
 let action=mod?({n:'new',o:'open',s:'save',e:'export',',':'audio'})[k]:({f1:'tutorial',f10:modal.open?'close':'menu',' ':'play',m:'mark'})[k];
 if(!action)return;
 if(k===' '&&modal.open&&e.target.matches('button'))return;
 e.preventDefault();
 if(action==='play'){if(playing)stop();else start()}else if(action==='mark')mark();else menuAct(action)
});
window.addEventListener('beforeunload',e=>{if(dirty){e.preventDefault();e.returnValue=true}});
for(const type of ['dragover','drop'])window.addEventListener(type,e=>{
 e.preventDefault();if(!modal.open&&type==='drop'){const f=e.dataTransfer.files[0];if(f)readFile(f,/\.wav$/i.test(f.name))}
});
$('#lamps').innerHTML=seq(16,()=>'<i></i>');
let saved=0;try{saved=+localStorage.getItem('vt-theme')}catch{}
finish(Number.isInteger(saved)&&palettes[saved]?saved:0);requestAnimationFrame(scope);
})();
