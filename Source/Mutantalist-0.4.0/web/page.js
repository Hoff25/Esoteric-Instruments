const $=s=>document.querySelector(s), screenPad=$('canvas'), ctx=screenPad.getContext('2d',{alpha:false});
const dlg=$('dialog'), file=$('#file'), notice=$('#notice'), decode=new TextDecoder();
let ui,bank,dsp,ac,node,ready,meter,midi,source,external=0,request=0,serial=0,working=false;
let dirty=true,installed=false,prepared=false,pointer=null,low=0,high=0,ack=0;
const meterData=new Float32Array(32);
const hint='Space to play   ·   Drop a WAV   ·   I for help';
function status(s=hint){notice.textContent=s}
function showPage(id){
  if(dlg.open)dlg.close('cancel');
  for(const s of dlg.querySelectorAll('section'))s.hidden=s.id!==id;
  dlg.returnValue='cancel';dlg.showModal();
}
$('#guide').onclick=()=>showPage('help');$('#about').onclick=()=>showPage('licenses');
function str(p){
  let bytes=new Uint8Array(ui.memory.buffer,p,Math.min(256,ui.memory.buffer.byteLength-p));
  return decode.decode(bytes.subarray(0,bytes.indexOf(0)));
}
function gradient(y,h,a,b){
  const ca=str(a),cb=str(b);if(ca===cb)return ca;
  const g=ctx.createLinearGradient(0,y,0,y+h);g.addColorStop(0,ca);g.addColorStop(1,cb);return g;
}
const draw={
  rect(x,y,w,h,r,a,b){
    ctx.fillStyle=gradient(y,h,a,b);
    if(!r)ctx.fillRect(x,y,w,h);
    else{ctx.beginPath();ctx.roundRect(x,y,w,h,r);ctx.fill();}
  },
  dot(x,y,r,a,b){
    ctx.fillStyle=gradient(y-r,2*r,a,b);ctx.beginPath();ctx.arc(x,y,r,0,Math.PI*2);ctx.fill();
  },
  stroke(x,y,u,v,w,c){
    ctx.strokeStyle=str(c);ctx.lineWidth=w;ctx.beginPath();ctx.moveTo(x,y);ctx.lineTo(u,v);ctx.stroke();
  },
  text(x,y,p,z,f,c,a){
    ctx.font=(f===3?'900 ':'bold ')+z+'px '+(f===2?'Consolas,monospace':f===3?'"Arial Black",Arial,sans-serif':'Arial,sans-serif');
    ctx.fillStyle=str(c);ctx.textAlign=['left','center','right'][a];ctx.textBaseline='middle';ctx.fillText(str(p),x,y+1);
  }
};
function resize(){
  const ratio=Math.max(1,Math.min(2.5,devicePixelRatio*screenPad.clientWidth/1040));
  screenPad.width=Math.round(1040*ratio);screenPad.height=Math.round(764*ratio);
  ctx.setTransform(screenPad.width/1040,0,0,screenPad.height/764,0,0);dirty=true;
}
window.addEventListener('resize',resize);
function paint(){
  if(meter){
    meter.getFloatTimeDomainData(meterData);
    if(meterData[29]===-.5){
      const v=i=>Math.round(meterData[i+24]*65536);
      const a=v(0)+65536*v(1),b=v(2)+65536*v(3),c=v(4);
      if(a!==low||b!==high||c!==ack){low=a;high=b;ack=c;dirty=true;}
    }
  }
  if(dirty){ui.show(low,high,serial!==0&&serial===ack);dirty=false;}
}
let prev=0;
function frame(t){if(t-prev>25||dirty){paint();prev=t;}requestAnimationFrame(frame);}
async function unpack(data){
  const b=atob(data),bytes=new Uint8Array(b.length);
  for(let i=0;i<b.length;i++)bytes[i]=b.charCodeAt(i);
  return new Response(new Blob([bytes]).stream().pipeThrough(new DecompressionStream('gzip'))).arrayBuffer();
}
async function boot(){
  const [wav,wasm,sound]=await Promise.all([unpack(assets.bank),unpack(assets.ui),unpack(assets.dsp)]);
  bank=wav;dsp=await WebAssembly.compile(sound);
  ui=(await WebAssembly.instantiate(wasm,{canvas:draw,wasi_snapshot_preview1:{fd_close:()=>8,fd_write:()=>8,fd_seek:()=>8}})).instance.exports;
  ui._initialize();resize();
  const addr=ui.reserve(bank.byteLength);
  new Uint8Array(ui.memory.buffer,addr,bank.byteLength).set(new Uint8Array(bank));
  if(!ui.load(1))throw Error('Missing study bank');
  prepared=true;status();paint();requestAnimationFrame(frame);
}
boot().catch(err=>status('Open this file in a current desktop Chrome or Edge. '+err.message));
async function sound(){
  if(ac?.state==='suspended')await ac.resume();
  if(ready)return ready;
  ready=(async()=>{
    ac=new AudioContext({sampleRate:48000,latencyHint:'interactive'});
    await ac.resume();
    await ac.audioWorklet.addModule('data:text/javascript;charset=utf-8,'+encodeURIComponent(assets.worklet));
    node=new AudioWorkletNode(ac,'mutantalist',{numberOfInputs:1,numberOfOutputs:2,outputChannelCount:[2,1],
      channelCount:1,channelCountMode:'explicit',channelInterpretation:'discrete',
      processorOptions:{module:dsp,pcm:bank.slice(assets.pcmOffset,assets.pcmOffset+96*48000*2),seed:1+Math.floor(Math.random()*2000000000)}});
    node.onprocessorerror=()=>status('Audio processor stopped. Reload this file to restart.');
    node.connect(ac.destination,0);
    meter=ac.createAnalyser();meter.fftSize=32;
    const mute=ac.createGain();mute.gain.value=0;
    node.connect(meter,1);meter.connect(mute).connect(ac.destination);
  })().catch(err=>{ready=null;status('Audio unavailable. '+err.message);throw err;});
  return ready;
}
function disconnect(){
  request++;
  if(midi){midi.onmidimessage=null;midi.close().catch(()=>{});midi=null;}
  if(source){source.disconnect();source.mediaStream.getTracks().forEach(t=>t.stop());source=null;}
  external=0;
}
async function chooseInput(list,label){
  if(!list.length)throw Error('No '+label+' inputs available.');
  if(list.length===1)return list[0];
  const sel=$('select');sel.replaceChildren(...list.map((x,i)=>new Option(x.name||x.label||label+' '+(i+1),i)));
  $('#pickTitle').textContent='Choose '+label+' input';showPage('devices');
  await new Promise(r=>dlg.addEventListener('close',r,{once:true}));
  if(dlg.returnValue!=='ok')throw Error('Connection cancelled.');
  return list[+sel.value];
}
async function connect(mode){
  disconnect();const id=request;
  try{
    if(mode===2){
      const access=await navigator.requestMIDIAccess();
      const port=await chooseInput([...access.inputs.values()],'MIDI');
      if(id!==request)return;
      await port.open();if(id!==request){port.close();return;}
      midi=port;midi.onmidimessage=e=>{const code=e.data[0];if([242,248,250,251,252,255].includes(code))node.port.postMessage({midi:code});};
      midi.onstatechange=()=>{if(midi===port&&port.state==='disconnected')act(ui.press(18));};
    }else{
      const list=(await navigator.mediaDevices.enumerateDevices()).filter(d=>d.kind==='audioinput');
      const dev=await chooseInput(list,'pulse');if(id!==request)return;
      const stream=await navigator.mediaDevices.getUserMedia({audio:{deviceId:dev.deviceId?{exact:dev.deviceId}:undefined,
        echoCancellation:false,autoGainControl:false,noiseSuppression:false},video:false});
      if(id!==request){stream.getTracks().forEach(t=>t.stop());return;}
      source=ac.createMediaStreamSource(stream);source.connect(node);
      stream.getAudioTracks()[0].onended=()=>{if(source?.mediaStream===stream)act(ui.press(18));};
    }
    external=mode;status(mode===2?'MIDI clock armed':'Pulse armed on input 1');
  }catch(err){
    if(id===request){act(ui.press(18));status('Clock input unavailable. '+err.message);}
  }
}
function dispatch(action){
  const user=!!ui.value(-5),clip=user&&!installed?ui.memory.buffer.slice(ui.custom(),ui.custom()+8*ui.value(-7)):null;
  const patch=ui.memory.buffer.slice(ui.patch(),ui.patch()+ui.patchLen());
  serial=serial%65535+1;
  node.port.postMessage({patch,clip,custom:user,action,serial},clip?[patch,clip]:[patch]);
  if(clip)installed=true;
}
async function act(action){
  dirty=true;
  if(action===-2)return;
  if(action===-3){file.value='';file.click();return;}
  if(action===-4){save();return;}
  if(action===-5){showPage('help');return;}
  if(action===-6){status('Join two slices before adding a new marker.');return;}
  if(action===120||action===18){disconnect();status();}
  // Capture a startup epoch so an earlier Play cannot fire after Stop.
  const ticket=request;
  if(!ready&&action!==17&&action!==33&&!ui.value(-2))return;
  try{await sound();}catch{disconnect();ui.press(18);dirty=true;return;}
  if(ticket!==request)return;
  dispatch(action);
  const mode=ui.value(-1);
  if(mode>=2&&ui.value(-2)&&external!==mode&&!working){
    working=true;try{await connect(mode);}finally{working=false;}
  }
}
async function loadFile(f){
  if(!f||!prepared)return;
  try{
    if(f.size>300*1024*1024||f.size<44)throw Error('Choose a WAV under 300 MB.');
    const bytes=await f.arrayBuffer(),p=ui.reserve(bytes.byteLength);
    new Uint8Array(ui.memory.buffer,p,bytes.byteLength).set(new Uint8Array(bytes));
    const name=new Uint8Array(ui.memory.buffer,ui.filename(),128);
    name.fill(0);name.set(new TextEncoder().encode(f.name.replace(/\.wav$/i,'').slice(0,23)));
    if(!ui.load(0))throw Error('Choose mono or stereo PCM or float WAV, up to 3 minutes.');
    installed=false;await act(120);status('Loaded '+f.name+' · '+ui.value(-4)+' slices');
  }catch(e){status(e.message);}
}
file.onchange=()=>loadFile(file.files[0]);
window.addEventListener('dragover',e=>{e.preventDefault();document.body.classList.add('drop');});
window.addEventListener('dragleave',()=>document.body.classList.remove('drop'));
window.addEventListener('drop',e=>{e.preventDefault();document.body.classList.remove('drop');loadFile(e.dataTransfer.files[0]);});
function save(){
  const p=ui.trim(),n=ui.frames(),samples=new Float32Array(ui.memory.buffer,p,n*2);
  const buf=new ArrayBuffer(44+n*4),d=new DataView(buf);
  const word=(p,v)=>d.setUint32(p,v,true);
  word(0,0x46464952);word(4,n*4+36);word(8,0x45564157);word(12,0x20746d66);word(16,16);
  word(20,0x20001);word(24,48000);word(28,192000);word(32,0x100004);word(36,0x61746164);word(40,n*4);
  for(let i=0;i<samples.length;i++){
    const v=Math.max(-1,Math.min(1,samples[i]))*32767;d.setInt16(44+2*i,Math.sign(v)*Math.round(Math.abs(v)),true);
  }
  const a=document.createElement('a');a.download='Mutantalist-cut-'+String(ui.value(0)+1).padStart(2,'0')+'.wav';
  a.href=URL.createObjectURL(new Blob([buf],{type:'audio/wav'}));a.click();setTimeout(()=>URL.revokeObjectURL(a.href),30000);
}
function xy(e){const r=screenPad.getBoundingClientRect();return [Math.floor((e.clientX-r.left)*1040/r.width),Math.floor((e.clientY-r.top)*764/r.height)];}
let last=null;
screenPad.onpointerdown=e=>{
  if(!prepared||pointer!==null||e.button===1)return;e.preventDefault();screenPad.focus();
  const [x,y]=xy(e),id=ui.hitTest(x,y),t=performance.now();
  const dbl=!!(last&&t-last.t<370&&Math.hypot(x-last.x,y-last.y)<5&&id===last.id);last=dbl?null:{t,x,y,id};
  const wasCustom=ui.value(-5);
  const a=ui.click(x,y,dbl,e.button===2);
  if(!wasCustom&&ui.value(-5)&&id!==229)installed=false;
  if(a>=-2){pointer=e.pointerId;screenPad.setPointerCapture(pointer);}
  act(a);
};
screenPad.onpointermove=e=>{
  if(!prepared)return;
  const [x,y]=xy(e);screenPad.style.cursor=['default','pointer','ew-resize','ns-resize'][ui.cursor(x,y)];
  if(e.pointerId===pointer)act(ui.drag(x,y,e.shiftKey));
};
function release(e){if(pointer===e.pointerId){pointer=null;ui.lift();dirty=true;}}
screenPad.onpointercancel=screenPad.onpointerup=screenPad.onlostpointercapture=release;
screenPad.oncontextmenu=e=>e.preventDefault();
screenPad.addEventListener('wheel',e=>{
  if(!prepared||!e.deltaY||e.ctrlKey)return;
  e.preventDefault();act(ui.wheel(...xy(e),e.deltaY<0?1:-1,e.shiftKey));
},{passive:false});
window.addEventListener('keydown',e=>{
  if(!prepared||dlg.open||e.altKey||e.metaKey||e.target.tagName==='BUTTON'&&e.key!=='Escape')return;
  const k=e.key.toUpperCase();
  if(e.ctrlKey&&k!=='O')return;
  const id=e.ctrlKey?120:/^F([1-9]|1[0-2])$/.test(k)?179+Number(k.slice(1)):/^[1-9]$/.test(k)?239+Number(k):
    ({' ':17,ESCAPE:18,L:16,K:33,B:6,F:7,P:8,R:23,I:35,M:19})[k];
  if(id==null)return;e.preventDefault();if(!e.repeat)act(ui.press(id));
});
window.addEventListener('pagehide',()=>{disconnect();if(ac)ac.close();});
