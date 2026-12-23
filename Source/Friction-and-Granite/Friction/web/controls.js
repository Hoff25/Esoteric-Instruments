const $=id=>document.getElementById(id);
const pad=$('pad'),hold=$('hold'),slider=$('body');
const initial={speed:.246,pressure:.604,body:0,size:.50,grit:.61,level:.34};
const sound={...initial,gate:0,reset:0};
let ctx=null,node=null,analyser=null,starting=null;
let sustained=false,heldKey=false,hand=null;
const notes=['Metal','Rubber','Glass'];
const trail=[];
const samples=new Float32Array(2048);
let awake=0;

function sync(){
  if(node) for(const key in sound)node.parameters.get(key).value=sound[key];
  const d=Math.min(distance2(sound.speed,sound.pressure,0),distance2(sound.speed,sound.pressure,1));
  const mode=sound.level===0?'Muted':!sound.gate?'Ready':!node?'Starting':sound.body>=.35&&sound.body<=.65?'Stretching':d<=.59?'Singing':sound.body<.5?'Creaking':'Ringing';
  if($('mode').textContent!==mode) $('mode').textContent=mode;
  document.querySelector('.led').classList.toggle('play',!!sound.gate && sound.level>0);
  $('coords').textContent='P '+Math.round(sound.pressure*100).toString().padStart(3,'0')+'   /   S '+Math.round(sound.speed*100).toString().padStart(3,'0');
  hold.setAttribute('aria-pressed',String(sustained));
  awake=performance.now()+1350;
  cursor();
}

async function start(){
  if(!window.AudioContext||!window.AudioWorkletNode)throw Error('AudioWorklet is unavailable.');
  if(!ctx||ctx.state==='closed')ctx=new AudioContext({latencyHint:'interactive'});
  const ac=ctx;
  if(ac.sampleRate<32000)throw Error('Choose an output running at 32 kHz or higher.');
  if(!ac.audioWorklet)throw Error('The browser blocked local audio.');
  await ac.resume();
  if(node)return;
  if(!starting){
    starting=(async()=>{
      // Direct file opens have an opaque origin in some Chromium builds.
      await ac.audioWorklet.addModule('data:text/javascript;charset=utf-8,'+encodeURIComponent(engineSource));
      if(ctx!==ac)return;
      const voice=new AudioWorkletNode(ac,'friction',{numberOfInputs:0,numberOfOutputs:1,outputChannelCount:[1],processorOptions:{bank}});
      voice.onprocessorerror=()=>{if(node===voice)fault(Error('The audio processor stopped.'));};
      analyser=ac.createAnalyser();
      analyser.fftSize=samples.length;
      voice.connect(analyser).connect(ac.destination);
      node=voice;
      sync();
    })().finally(()=>{starting=null;});
  }
  await starting;
}
function fault(error){
  halt();
  if(node)node.disconnect();
  if(ctx)ctx.close().catch(()=>{});
  ctx=null;node=null;analyser=null;
  $('error').textContent=error.message+' Open this file directly in Chrome or Edge and try again.';
  $('error').hidden=false;
}
// Movement is explicit. Trace stores only the pad, so the dials and
// material always stay live. The example runs only on pressing Loop.
let path=[[0,.22,.08],[1200,.38,.16],[2400,.23,.54],[3460,.465,.655],
          [4400,.465,.655],[5300,.809,.353],[6150,.809,.353],[7200,.29,.55],[8200,.22,.08]];
let armed=false,take=null,epoch=0,looping=false;
function motionLabels(){
  $('trace').setAttribute('aria-pressed',String(armed));
  $('trace').textContent=take?'Tracing':armed?'Drag…':'Trace';
  $('loop').setAttribute('aria-pressed',String(looping));
}
function capturePoint(end=false){
  if(!take)return;
  const t=Math.min(30000,performance.now()-epoch);
  if(!end&&t<30000&&t-take.at(-1)[0]<12)return;
  if(t>take.at(-1)[0])take.push([t,sound.speed,sound.pressure]);
  if(end||t===30000){
    if(t>=100)path=take;
    take=null;armed=false;motionLabels();
  }
}
function replay(now){
  const duration=path.at(-1)[0];
  const t=Math.max(0,now-epoch)%(duration+120);
  let i=1;
  while(i<path.length&&path[i][0]<t)i++;
  const a=path[i-1],b=path[i]||[duration+120,path[0][1],path[0][2]];
  const f=(t-a[0])/(b[0]-a[0]);
  locate(a[1]+f*(b[1]-a[1]),a[2]+f*(b[2]-a[2]));
}
$('trace').onclick=()=>{
  const enable=!armed;halt();armed=enable;motionLabels();
};
$('loop').onclick=()=>{
  const enable=!looping;halt();
  if(enable){looping=true;epoch=performance.now();replay(epoch);motionLabels();contact();}
};
function contact(){
  sound.gate=(looping||sustained||heldKey||hand!==null)?1:0;
  sync();
  if(sound.gate && (!node||ctx.state!=='running')){
    $('error').hidden=true;
    start().catch(fault);
  }
}
function halt(){
  looping=false;armed=false;take=null;motionLabels();
  const held=hand;
  hand=null;
  if(held!==null&&pad.hasPointerCapture(held))pad.releasePointerCapture(held);
  sustained=false; heldKey=false; sound.gate=0; trail.length=0;
  sound.reset=(sound.reset+1)%65536;
  sync();
}
function reset(){
  const quiet=Math.min(sound.level,initial.level);
  Object.assign(sound,initial,{level:quiet});
  halt();
  material(0);
  for(const name of ['size','grit','level']) knob(name,sound[name]);
}
function locate(x,y){
  sound.speed=clamp01(x); sound.pressure=clamp01(y);
  trail.push({x:sound.speed,y:1-sound.pressure,t:performance.now()});
  if(trail.length>85)trail.shift();
  sync();
}
function point(e){
  if(!pad.clientWidth||!pad.clientHeight){halt();return;}
  const r=pad.getBoundingClientRect();
  locate((e.clientX-r.left-pad.clientLeft)/pad.clientWidth,1-(e.clientY-r.top-pad.clientTop)/pad.clientHeight);
}
pad.addEventListener('pointerdown',e=>{
  if(e.button!==0||hand!==null)return;
  e.preventDefault();pad.focus({preventScroll:true});
  if(looping)halt();
  hand=e.pointerId;pad.setPointerCapture(hand);point(e);
  if(armed){epoch=performance.now();take=[[0,sound.speed,sound.pressure]];motionLabels();}
  contact();
});
pad.addEventListener('pointermove',e=>{if(e.pointerId===hand)point(e);});
pad.addEventListener('pointerup',e=>{
  if(e.pointerId===hand){point(e);capturePoint(true);hand=null;contact();}
});
for(const event of ['pointercancel','lostpointercapture'])pad.addEventListener(event,e=>{if(e.pointerId===hand)halt();});
pad.addEventListener('contextmenu',e=>e.preventDefault());
hold.onclick=()=>{if(looping)halt();sustained=!sustained;contact();};
$('stop').onclick=halt;
$('reset').onclick=reset;
window.addEventListener('blur',halt);
window.addEventListener('pagehide',halt);
document.addEventListener('visibilitychange',()=>{if(document.hidden)halt();});

function material(value){
  const wasRubber=sound.body>=.35&&sound.body<=.65;
  slider.value=String(Math.round(1000*clamp01(value)));
  sound.body=Number(slider.value)/1000;
  const pureRubber=sound.body>=.35&&sound.body<=.65;
  if(wasRubber!==pureRubber)map();
  const label=pureRubber?notes[1]:sound.body===0?notes[0]:sound.body===1?notes[2]:
    sound.body<.35?notes[0]+' / '+notes[1]:notes[1]+' / '+notes[2];
  $('materialName').textContent=label;
  slider.setAttribute('aria-valuetext',label);
  document.querySelectorAll('[data-pos]').forEach(b=>b.classList.toggle('active',Number(b.dataset.pos)===Number(slider.value)));
  sync();
}
// A second finger does not generate a click while the first plays the pad.
for(const button of document.querySelectorAll('button')){
  // Mouse/touch clicks return playing focus to the pad. Tab navigation
  // keeps ordinary button behavior for Space and Enter.
  button.addEventListener('click',e=>{if(e.detail>0)pad.focus({preventScroll:true});});
  button.addEventListener('pointerdown',e=>{
    if(e.pointerType==='touch'&&!e.isPrimary){e.preventDefault();button.click();}
  });
}
slider.oninput=()=>material(Number(slider.value)/1000);
for(const button of document.querySelectorAll('[data-pos]'))button.onclick=()=>material(Number(button.dataset.pos)/1000);
function wheel(e){
  if(e.ctrlKey||e.metaKey||!e.deltaY)return;
  e.preventDefault();
  const amount=e.deltaMode?Math.sign(e.deltaY)*55:Math.min(110,Math.max(-110,e.deltaY));
  material(sound.body+amount*.0008*(e.shiftKey?.2:1));
}
pad.addEventListener('wheel',wheel,{passive:false});
slider.addEventListener('wheel',wheel,{passive:false});

function knob(name,value){
  const range=$(name);
  range.value=Math.round(100*clamp01(value));
  sound[name]=Number(range.value)/100;
  const parent=range.closest('.dial');
  parent.style.setProperty('--angle',(sound[name]*270-135)+'deg');
  parent.querySelector('output').textContent=range.value+'%';
  parent.querySelector('.sweep').setAttribute('stroke-dasharray',(sound[name]*100)+' 100');
  sync();
}
function makeDial(name,title,description){
  const container=document.createElement('label');
  container.className='dial';
  container.title=description+' · Drag up or down. Double-click to reset.';
  let marks='';
  for(let i=0;i<31;i++){
    marks+='<path d="M50 1V'+(i%5===0?8:5)+'" transform="rotate('+(i*9-135)+' 50 50)"/>';
  }
  container.innerHTML='<span class="dial-body"><svg viewBox="0 0 100 100" aria-hidden="true"><g stroke="#c3c6b9" stroke-width="1.25">'+marks+'</g><path fill="none" stroke="#181a1b" stroke-width="3" d="M21.716 78.284a40 40 0 1 1 56.568 0"/><path class="sweep" fill="none" stroke="#fa995e" stroke-width="3" d="M21.716 78.284a40 40 0 1 1 56.568 0" pathLength="100"/></svg><span class="rotor"><span class="pointer"></span></span><input type="range" min="0" max="100" step="1" id="'+name+'" aria-label="'+title+'"></span><span class="engraved">'+title+'</span><output class="value" for="'+name+'"></output>';
  $('controls').append(container);
  const el=$(name);
  let drag=null;
  el.oninput=()=>knob(name,Number(el.value)/100);
  el.onpointerdown=e=>{
    if(e.button!==0||drag!==null)return;
    e.preventDefault();
    el.focus({preventScroll:true});
    el.setPointerCapture(e.pointerId);
    drag={key:e.pointerId,x:e.clientX,y:e.clientY,value:sound[name]};
  };
  el.onpointermove=e=>{
    if(!drag||e.pointerId!==drag.key)return;
    knob(name,drag.value+(drag.y-e.clientY+(e.clientX-drag.x)*.5)/(e.shiftKey?640:158));
  };
  el.onlostpointercapture=el.onpointercancel=el.onpointerup=e=>{if(drag&&e.pointerId===drag.key)drag=null;};
  el.addEventListener('wheel',e=>{
    if(e.ctrlKey||e.metaKey)return;
    e.preventDefault();knob(name,sound[name]-Math.sign(e.deltaY)*(e.shiftKey?.01:.035));
  },{passive:false});
  el.ondblclick=()=>knob(name,initial[name]);
  knob(name,initial[name]);
}
window.addEventListener('keydown',e=>{
  if(e.key==='Escape'){halt();return;}
  if(e.ctrlKey||e.metaKey||e.altKey)return;
  if(e.key==='h'||e.key==='H'){if(!e.repeat)hold.click();return;}
  if(['1','2','3'].includes(e.key)){material((Number(e.key)-1)/2);return;}
  if(e.code==='Space'&&e.target.tagName!=='BUTTON'){
    e.preventDefault();if(!e.repeat){if(looping)halt();heldKey=true;contact();}return;
  }
  if(e.target.tagName==='INPUT')return;
  const step=e.shiftKey?.005:.024;
  let x=0,y=0;
  switch(e.key){
    case 'ArrowUp':y=step;break;
    case 'ArrowDown':y=-step;break;
    case 'ArrowLeft':x=-step;break;
    case 'ArrowRight':x=step;break;
    default:return;
  }
  e.preventDefault();locate(sound.speed+x,sound.pressure+y);
});
window.addEventListener('keyup',e=>{if(e.code==='Space'&&heldKey){heldKey=false;contact();}});

function canvas(id){
  const c=$(id), d=Math.min(window.devicePixelRatio||1,2),w=c.clientWidth,h=c.clientHeight;
  c.width=Math.round(w*d);c.height=Math.round(h*d);
  const g=c.getContext('2d'); g.setTransform(d,0,0,d,0,0);
  return {g,w,h};
}
function grid(g,w,h,cols,rows,scale){
  g.beginPath();
  for(let x=0;x<=cols;x++){
    let k=Math.round(w*x/cols)+.5;g.moveTo(k,0);g.lineTo(k,h);
  }
  for(let y=0;y<=rows;y++){
    let k=Math.round(h*y/rows)+.5;g.moveTo(0,k);g.lineTo(w,k);
  }
  g.lineWidth=1;g.strokeStyle='rgba(133,195,166,.13)';g.stroke();
  g.beginPath();
  for(let x=1;x<cols*scale;x++){
    let u=Math.round(x*w/(cols*scale))+.5, l=x%scale===0?8:3;
    g.moveTo(u,0);g.lineTo(u,l);g.moveTo(u,h);g.lineTo(u,h-l);
  }
  for(let y=1;y<rows*scale;y++){
    let v=Math.round(y*h/(rows*scale))+.5,l=y%scale===0?8:3;
    g.moveTo(0,v);g.lineTo(l,v);g.moveTo(w,v);g.lineTo(w-l,v);
  }
  g.strokeStyle='rgba(173,219,192,.38)';g.stroke();
}
// Recover centers and radii directly from the quadratic used for the friction resonances.
function ellipse(zone){
  function axis(f){
    const c=f(0),d=f(1)-c,e=f(-1)-c,a=(d+e)/2;
    return [(e-d)/(4*a),1/Math.sqrt(a)];
  }
  const [x,rx]=axis(u=>distance2(u,0,zone)),[y,ry]=axis(v=>distance2(0,v,zone));
  return {x,y:1-y,rx,ry};
}
const islands=[ellipse(0),ellipse(1)];
let pen,scopeView;
function map(){
  const {g,w,h}=canvas('terrain');
  pen=canvas('cursor');scopeView=canvas('wave');
  grid(g,w,h,12,8,5);
  for(const [index,zone] of islands.entries()){
    const x=zone.x*w,y=zone.y*h,rx=w*zone.rx,ry=h*zone.ry;
    g.save();g.translate(x,y);
    const aura=g.createRadialGradient(0,0,0,0,0,rx*1.9);
    aura.addColorStop(0,'rgba(100,204,154,.09)');aura.addColorStop(.52,'rgba(120,225,171,.13)');aura.addColorStop(1,'rgba(96,200,146,0)');
    g.fillStyle=aura;g.fillRect(-2*rx,-2*rx,4*rx,4*rx);
    // Faint engraved ripples outside the two precise capture boundaries.
    for(let i=1;i<=29;i++){
      const n=i/29,r=1.03+n*2.8;
      g.beginPath();
      for(let j=0;j<=250;j++){
        const a=2*Math.PI*j/250,warp=.36*Math.sin(3*a+index+2*n)+.13*Math.cos(5*a+3*n)+.081*Math.sin(8*a+2*n);
        const u=(r+n*warp*2.3)*rx*Math.cos(a)-rx*n*(1.9-index*2),v=(r+n*warp*1.8)*ry*Math.sin(a)-ry*n*Math.sin(a*2+n*1.4);
        g.lineTo(u,v);
      }
      g.closePath();g.strokeStyle='rgba(130,216,171,'+(.45*Math.pow(1-n,2.4))+')';g.lineWidth=i%4?1:1.55;g.stroke();
    }
    for(const rad of [Math.sqrt(1.06),Math.sqrt(.59)]){
      g.beginPath();g.ellipse(0,0,rx*rad,ry*rad,0,0,Math.PI*2);
      g.strokeStyle=rad>1?'#a1edbd':'#94d6ac';g.lineWidth=rad>1?1.8:1;
      g.shadowColor='#65d795';g.shadowBlur=rad>1?7:0;g.stroke();g.shadowBlur=0;
      if(rad<1){g.fillStyle='rgba(16,44,35,.60)';g.fill();}
    }
    const size=Math.max(9,Math.min(w/48,13));
    g.strokeStyle='#b4efc6';g.lineWidth=1.65;g.beginPath();
    for(let j=0;j<=50;j++){
      const a=j/50;g.lineTo((a-.5)*size*2.8,-size*.52+size*.38*Math.sin(2*Math.PI*a*(index+1)));
    }
    g.stroke();
    g.fillStyle='#b4efc6';g.textAlign='center';g.textBaseline='middle';g.font='600 '+size+'px Consolas, monospace';g.fillText(sound.body>=.35&&sound.body<=.65?'PULL':'SING',0,size*.75);
    g.restore();
  }
  cursor();oscilloscope();
}
function cursor(){
  if(!pen)return;
  const {g,w,h}=pen,x=sound.speed*w,y=(1-sound.pressure)*h,now=performance.now();
  g.clearRect(0,0,w,h);
  const on=!!sound.gate;
  g.setLineDash([3,5]);g.strokeStyle='rgba(255,176,112,.62)';g.lineWidth=1;
  g.beginPath();g.moveTo(x,0);g.lineTo(x,h);g.moveTo(0,y);g.lineTo(w,y);g.stroke();g.setLineDash([]);
  g.fillStyle='#ff995c';g.fillRect(x-4,0,8,3);g.fillRect(x-4,h-3,8,3);g.fillRect(0,y-4,3,8);g.fillRect(w-3,y-4,3,8);
  while(trail.length&&now-trail[0].t>340)trail.shift();
  for(let i=1;i<trail.length;++i){
    const a=trail[i-1],b=trail[i],t=1-(now-b.t)/340;
    g.strokeStyle='rgba(255,155,83,'+(.9*t)+')';g.beginPath();g.lineWidth=1+3*t;
    g.moveTo(a.x*w,a.y*h);g.lineTo(b.x*w,b.y*h);g.stroke();
  }
  g.strokeStyle='#ffab72';g.lineWidth=1.5;g.shadowColor='#ff853a';g.shadowBlur=on?13:5;
  g.beginPath();g.arc(x,y,on?16:12,0,2*Math.PI);g.stroke();
  g.beginPath();g.arc(x,y,on?7:5,0,2*Math.PI);g.fillStyle=on?'#ffe6b4':'#ff995c';g.fill();
  g.shadowBlur=0;
}
function oscilloscope(){
  const {w,h,g}=scopeView;
  g.clearRect(0,0,w,h);grid(g,w,h,8,4,3);
  if(analyser)analyser.getFloatTimeDomainData(samples);else samples.fill(0);
  const length=Math.min(1470,Math.floor((ctx?ctx.sampleRate:48000)*.014));
  let offset=0;
  for(let i=1;i<samples.length-length;i++){if(samples[i-1]<=0&&samples[i]>0){offset=i;break;}}
  g.strokeStyle='#a5efba';g.lineWidth=1.35;g.shadowColor='#6be693';g.shadowBlur=6;g.beginPath();
  for(let j=0;j<length;j++)g.lineTo(j*w/(length-1),h*(.5-samples[j+offset]*.81));
  g.stroke();g.shadowBlur=0;
}
function frame(now){
  if(looping)replay(now);
  if(take)capturePoint();
  if(sound.gate||now<awake){oscilloscope();cursor();}
  requestAnimationFrame(frame);
}
makeDial('size','Size','Larger bodies resonate lower');
makeDial('grit','Roughness','More texture and uneven slip');
makeDial('level','Level','Output volume');
new ResizeObserver(map).observe(pad);
new ResizeObserver(map).observe($('scope'));
material(0);
map();
requestAnimationFrame(frame);
