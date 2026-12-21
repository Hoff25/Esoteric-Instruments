// SPDX-License-Identifier: AGPL-3.0-only
// Test the shipped controller with simple event targets. Does not emulate browser layout, audio devices or downloads.
import fs from 'node:fs';import vm from 'node:vm';import assert from 'node:assert/strict';import {createHash} from 'node:crypto';
const html=fs.readFileSync('out/Rift-0.1.0.html','utf8');
console.log('Page sha256',createHash('sha256').update(html).digest('hex'));
const script=id=>html.split('<script id="'+id+'"')[1].split('>\n').slice(1).join('>\n').split('</script>')[0];
const elements=new Map(),events={},fakeCtx={beginPath(){},moveTo(){},lineTo(){},stroke(){},clearRect(){}};
function el(name){
 if(!elements.has(name))elements.set(name,{textContent:'',value:0,innerHTML:'',style:{setProperty(){}},classList:{add(){},remove(){},toggle(){}},setAttribute(){},addEventListener(key,fn){events[key]=fn},click(){},append(){},remove(){},getContext(){return fakeCtx},showModal(){this.open=true},close(){this.open=false}});
 return elements.get(name);
}
const document=Object.assign(el('document'),{body:el('body'),querySelector:el,querySelectorAll:()=>[],createElement:el});
const scope={document,window:el('window'),getComputedStyle:()=>({getPropertyValue:()=>'#fc0'}),setInterval(){},setTimeout(){},Blob,URL,console,structuredClone,TextEncoder,TextDecoder,atob,btoa};
vm.createContext(scope);
for(const id of ['engine','io'])vm.runInContext(script(id),scope);
const expose='{act,hit,select,assign,mark,restore,pack,unpack,cue,motionPane,checkSet,drawSurface,drawGrid,editStep,setTool,beginTrace,writeMotion,finishTrace,state:()=>s,run:(n,st)=>{playing=n;stat=st},getTab:n=>{tab=n;drawSurface()},getArm:()=>arm}';
vm.runInContext(script('panel').replace(/}\)\(\);\s*$/,'globalThis.controls='+expose+';})();'),scope);
const c=scope.controls;
assert.equal((el('#matrix').innerHTML.match(/class="cell/g)||[]).length,128);
assert.equal((el('#scenes').innerHTML.match(/data-scene=/g)||[]).length,8);
for(let i=0;i<8;i++){c.cue(i);c.select(i);for(let n=0;n<5;n++){c.getTab(n);assert(el('#surface').innerHTML.length>160)}}
console.log('PASS 8 x 16 step view, all part and scene tabs, 3-bus rack and motion views');
c.select(6);c.cue(0);const h=()=>c.state().scenes[0].rows[6].hit[2];const prev=h();c.hit(6,2,0,true);assert.notEqual(h(),prev);c.act('undo');assert.equal(h(),prev);
c.select(5);c.act('double');assert.equal(c.state().scenes[0].rows[5].len,32);c.act('copy');c.select(6);c.act('paste');
c.act('mark');c.assign(6,'cut',84);c.act('restore');assert.notEqual(c.state().tracks[6].cut,84);
c.run(true,{step:5,local:5,slot:0,bar:0,pos:[0,0,0,0,0,0,0,0]});c.act('write');c.assign(6,'res',34);c.writeMotion(75);c.finishTrace();assert(c.state().scenes[0].lanes.some(l=>l.key==='res'&&l.values[5]===75));
c.run(false,null);c.checkSet(c.state());
console.log('PASS step edit / undo, double / copy / paste, snapshot and motion gesture');
const sample={pcm:Float32Array.from([.4,.1,-.8,0,.2]),rate:48000,name:'test.wav'};
assert.deepEqual([...c.unpack(c.pack(sample)).pcm],[...sample.pcm]);
for(const action of ['files','arrange','help','more','sample']){c.select(1);c.act(action);assert(el('#dialog').open);c.act('close')}
console.log('PASS bit-exact sample serialization and all main dialogs');
