// SPDX-License-Identifier: AGPL-3.0-only
// Regression harness for asynchronous audio startup and save confirmation.
// Runs the instrument's actual event handlers with a minimal stand-in for the DOM.
import vm from 'node:vm';
import fs from 'node:fs';
import assert from 'node:assert/strict';
const read=f=>fs.readFileSync(new URL('../'+f,import.meta.url),'utf8');
const env=vm.createContext({console,TextEncoder,TextDecoder,structuredClone,URL,Blob,clearTimeout,setTimeout:()=>0,setInterval:()=>0,requestAnimationFrame:()=>0});
for(const f of ['dist/engine.js','dist/session.js','dist/fill.js'])vm.runInContext(read(f),env);
vm.runInContext(`
const el={addEventListener(){},showModal(){this.open=true},classList:{add(){},remove(){},toggle(){}},style:{removeProperty(){},setProperty(){}},close(){this.open=false},setAttribute(){},click(){},remove(){},append(){},value:'My music'};
const document={...el,body:el,documentElement:el,querySelector(){return el},querySelectorAll(){return []},createElement(){return el}},window=el;
`,env);
const src=read('src/ui.js').replace(/\}\)\(\);\s*$/,'');
vm.runInContext(src+`
 let go,events=[];
 buildAudio=()=>new Promise(res=>go=res);
 send=(cmd,...args)=>events.push(cmd);
 globalThis.test={act,menuAct,start:()=>go(),events,dirty:()=>dirty,idea:()=>!!draft,playing:()=>playing};
})();`,env);
let t=env.test;
t.act('gen');t.act('part',5);t.act('tab',4);t.act('preview');t.act('gen');
t.start();await new Promise(resolve=>setImmediate(resolve));
assert(!t.events.includes('audition'),'stale GEN audition in Manual');assert.equal(t.idea(),false);
console.log('PASS disabling GEN while audio starts invalidates pending Answer');
t.act('stop');t.act('pad',0);assert(t.dirty());
t.menuAct('download');assert(t.dirty(),'pending/cancelled save must retain protection');
t.menuAct('confirmSave');assert(!t.dirty(),'confirming download clears warning');
t.act('pad',2);t.menuAct('download');t.act('pad',4);t.menuAct('confirmSave');assert(t.dirty());
console.log('PASS pending, cancelled, confirmed, and stale saves');
