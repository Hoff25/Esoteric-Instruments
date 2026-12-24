const {chromium}=require('playwright'),assert=require('node:assert/strict');
const path=require('node:path'),fs=require('node:fs'),{pathToFileURL}=require('node:url');
(async()=>{
const browser=await chromium.launch({executablePath:process.env.CHROME||'C:/Program Files/Google/Chrome/Application/chrome.exe',headless:true,
 args:['--mute-audio','--disable-background-timer-throttling','--use-fake-device-for-media-stream','--use-fake-ui-for-media-stream']});
try {
 const p=await browser.newPage({viewport:{width:1250,height:890},acceptDownloads:true});
 const errors=[];
 p.on('pageerror',e=>{errors.push(e.message);console.error(e.message.slice(0,200))});
 p.on('request',r=>{if(/^https?:/.test(r.url()))errors.push(r.url())});
 p.on('console',m=>{if(m.type()==='error')console.error(m.text().slice(-260))});
 const wait=async s=>p.waitForFunction(s,null,{timeout:6000}).catch(async e=>{
   console.log(s,await p.evaluate(()=>[notice.textContent,serial,ack,low,high,ac?.state,ac?.currentTime,Array.from(meterData.slice(24))]));throw e;});
 await p.goto(pathToFileURL(path.resolve(process.argv[2]||'../Mutantalist-0.4.0.html')).href);
 await wait('prepared');
 const c=p.locator('canvas'),box=await c.boundingBox();
 const pos=(x,y)=>({x:x*box.width/1040,y:y*box.height/764});
 const click=(x,y)=>c.click({position:pos(x,y)});
 const value=id=>p.evaluate(i=>ui.value(i),id);
 const press=k=>p.keyboard.press(k);
 const shot=i=>c.screenshot({path:'build/page'+i+'.png'});
 await shot(0);
 await click(320,149);await wait('ack===serial&&serial>0&&(low&0xffffff)>0');
 assert.equal(await value(-2),1);
 await p.evaluate(()=>{
   const tap=ac.createChannelSplitter(2);node.connect(tap,0,0);
   window.meters=[0,1].map(i=>{const a=ac.createAnalyser();a.fftSize=2048;tap.connect(a,i,0);return a;});
   window.peak=()=>meters.map(a=>{const v=new Float32Array(a.fftSize);a.getFloatTimeDomainData(v);return Math.max(...v);});
 });
 await wait('peak().every(n=>n>.001&&n<=1)');
 console.log('PASS nonzero stereo signal from the live worklet');
 await press('Escape');await wait('ack===serial&&!(low&0xffffff)');
 console.log('PASS offline startup, real AudioWorklet, playback and Stop');
 await click(745,225);
 for(let i=0;i<12;i++){
   await click(170+i%3*301,334+Math.floor(i/3)*60);
   await wait('ack===serial&&(low&0xffffff)>0');
   assert.equal(await value(0),i);
 }
 await shot(6);await press('Escape');
 for(let i=0;i<6;i++){
   await click([90,200,310,447,555,663][i],225);assert.equal(await value(-3),i);await shot(i);
 }
 await click(311,334);assert.equal(await value(-10),1);
 await click(555,225);await click(412,335);assert.equal(await value(-9),2);
 await click(447,225);await click(844,345);assert.ok(await value(163)>60);
 await click(310,225);const before=await value(-8);await click(115,298);assert.equal(await value(-8),1-before);
 console.log('PASS seven panels, twelve studies, LFO, FX, grain, bass');
 await click(200,225);await click(725,482);assert.equal(await value(-5),1);
 await click(330,485);assert.equal(await value(-4),8);
 const move=(x,y)=>p.mouse.move(box.x+pos(x,y).x,box.y+pos(x,y).y);
 await move(190,343);await p.mouse.down();await move(222,342);await p.mouse.up();
 const mark=await value(301);assert.ok(mark>50000);
 await p.keyboard.down('Shift');await p.mouse.wheel(0,-100);await p.keyboard.up('Shift');
 await wait('ui.value(301)==='+String(mark+1));
 await c.dblclick({position:pos(260,370)});assert.equal(await value(-4),9);
 await c.click({button:'right',position:pos(260,370)});assert.equal(await value(-4),8);
 await click(555,489);assert.equal(await value(-4),7);
 await click(745,224);await click(125,331);await click(881,281);assert.equal(await value(-4),7);
 await click(120,484);assert.ok(await value(-4)>1);
 await click(330,485);await click(345,355);
 const download=p.waitForEvent('download');await click(875,490);
 const out=await download;const fn=await out.path();const bytes=fs.readFileSync(fn);
 assert.equal(bytes.length,44+48000*4);assert.equal(bytes.readUInt16LE(22),2);
 await p.locator('#file').setInputFiles({name:'reimport.wav',mimeType:'audio/wav',buffer:bytes});
 await wait('ui.value(-7)===48000');assert.equal(await value(-5),1);
 await press('Space');await wait('ack===serial&&(low&0xffffff)>0');
 await wait('ui.value(-2)===0');
 await p.locator('#file').setInputFiles({name:'bad.wav',mimeType:'audio/wav',buffer:Buffer.alloc(64)});
 await wait('notice.textContent.includes("mono or stereo")');
 assert.equal(await value(-7),48000);
 console.log('PASS waveform selection, drag, single-frame nudge, split, join, My Sample, 48 kHz cut, WAV reload, one-shot, malformed WAV');
 await p.evaluate(()=>{const port={open:async()=>{},close:async()=>{}};
   window.testPort=port;Object.defineProperty(navigator,'requestMIDIAccess',{value:async()=>({inputs:new Map([['a',port]])})});});
 await click(277,644);await click(90,148);await wait('external===2&&serial===ack');
 await p.evaluate(()=>{for(const n of [250,248])testPort.onmidimessage({data:[n]});});
 await wait('(low&0xffffff)>0');await press('Escape');await wait('external===0&&ack===serial&&!(low&0xffffff)');
 console.log('PASS simulated MIDI Start, clock pulse and disconnect');
 await press('i');assert.ok(await p.locator('dialog').isVisible());await press('Escape');
 assert.deepEqual(errors,[]);console.log('PASS no page errors or network requests');
} finally {await browser.close()}
})().catch(err=>{console.error(err);process.exit(1)});
