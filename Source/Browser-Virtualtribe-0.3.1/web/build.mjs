// SPDX-License-Identifier: AGPL-3.0-only
import fs from 'node:fs';
import {fileURLToPath} from 'node:url';
process.chdir(fileURLToPath(new URL('.',import.meta.url)));
const read=f=>fs.readFileSync(f,'utf8');
let html=read('src/index.tpl.html').replace('/*STYLE*/',()=>read('src/deck.css'));
const js=(id,f,plain=false)=>{
  const src=read(f);
  if(/<\/script/i.test(src))throw Error(f);
  return '<script id="'+id+'"'+(plain?' type="text/plain"':'')+'>\n'+src+'\n</script>';
};
const blocks=[js('vt-engine','dist/engine.js'),js('vt-session','dist/session.js'),js('vt-fill','dist/fill.js'),js('vt-worklet','src/worklet.js',true),js('vt-export','src/bounce.js',true),js('vt-app','src/ui.js')];
html=html.replace('<!--SCRIPTS-->',()=>blocks.join('\n'));
fs.writeFileSync('dist/index.html',html);
console.log('Single-page Virtualtribe 0.3.1',Buffer.byteLength(html),'bytes');
