// SPDX-License-Identifier: AGPL-3.0-only
// Build the instrument directly from the 0.3.1 primitives, retaining its testable reference player.
import fs from 'node:fs';
import {fileURLToPath} from 'node:url';
import vm from 'node:vm';
process.chdir(fileURLToPath(new URL('.',import.meta.url)));
const read=f=>fs.readFileSync(f,'utf8');
const base=read('../web/dist/engine.js');
function section(start,stop) {
  const a=base.indexOf(start), b=base.indexOf(stop,a+1);
  if(a<0||b<a)throw new Error('0.3.1 source changed at '+start);
  return base.slice(a,b);
}
const heritage=[
  section('const TAU =','    class Synth extends'),
  section('class Player extends','    class Channel'),
  section('class Line {','    class Effects'),
  section('class Clock {','    function scoreChanged')
].join('\n');
const code=['// SPDX-License-Identifier: AGPL-3.0-only\n"use strict";\n(()=>{',heritage,read('score.js'),read('effects.js'),read('instrument.js'),
  'globalThis.Rift={Deck,Processor,makeSet,makeTrack,makeRow,checkSet,FX,LFO,DEST,DIV,PARTS,NOTES,TIMES,MODTIME,VOICES,PATHS,fields,clip,rateText,noteText,updateCell};})();'].join('\n');
new vm.Script(code);
fs.mkdirSync('../out',{recursive:true});
fs.writeFileSync('../out/rift-engine.js',code);
if (!process.argv.includes('--core')) {
  const app=read('panel.js'), audio=read('worklet.js'), io=read('../web/dist/session.js'), worker=read('worker.js');
  for(const s of [app,audio,io,worker])new vm.Script(s);
  function script(id,s,hidden=false) {
    if(/<\/script/i.test(s))throw Error(id);
    return '<script id="'+id+'"'+(hidden?' type="text/plain"':'')+'>\n'+s+'\n</script>';
  }
  const html=read('panel.html').replace('/*STYLES*/',()=>read('panel.css')).replace('<!--SCRIPTS-->',()=>[
    script('engine',code),script('io',io),script('audio',audio,true),script('worker',worker,true),script('panel',app)
  ].join('\n'));
  fs.writeFileSync('../out/Rift-0.1.0.html',html);
  console.log('RIFT standalone player',Buffer.byteLength(html));
}
