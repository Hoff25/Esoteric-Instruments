from pathlib import Path as P
import json,re,base64
blob=P('data/voices.pcm').read_bytes()
idx=json.loads(P('data/index.json').read_text())
def nums(l):
    return ','.join(map(str,l))
def content(b):
    return ',\n'.join(nums(b[k:k+48]) for k in range(0,len(b),48))
P('build/data.h').write_text('''#pragma once
#include <stdint.h>
static constexpr int offsets[] = {%s};
static constexpr int lengths[] = {%s};
static constexpr const char* names[] = {%s};
static const uint8_t pcm[] = {%s};
'''%(nums(t['offset'] for t in idx),nums(t['size'] for t in idx),','.join(json.dumps(t['name']) for t in idx),content(blob)))
small=b''
for j in [*range(7),*range(23,32)]:
    n=idx[j]['offset']
    assert idx[j]['size']==238
    small+=blob[n:n+238]
P('build/small.h').write_text('const uint8_t mini[] PROGMEM={'+content(small)+'};\n')
# Translate the small, explicitly delimited numeric subset. C++ and JS are tested against each other.
def common(f):
    code=P(f).read_text(encoding="utf-8").split('// BEGIN SHARED')[1].split('// END SHARED')[0]
    code=re.sub(r'inline (?:void|double|int|bool|Text) (\w+)\(([^)]*)\)',lambda m:
        'function '+m[1]+'('+','.join(t.split()[-1] for t in m[2].split(',') if t)+')',code)
    return re.sub(r'\b(int|double|bool|auto|Text) ', 'let ',code)
core='''const uint16_t=x=>x&65535, uint8_t=x=>x&255, truncInt=Math.trunc, wide=x=>x, readCell=(d,i)=>d[i];
function makeEngine(){ return {v:{pos:0,phase:0,active:false,remainder:0,cycles:0,delta:0},source:0,armed:false,transport:true,rate:48000,div:2,clock:0,hits:0,pulseCount:0,guard:0,high:false,timeout:0,pulseFlash:0,hp:0,prev:0,gain:0,target:0,
 subMix:0,subTarget:0,subHP:0,oldSub:0,last:0,flange:0,phaser:0,fTarget:0,pTarget:0,lfo:0,lfoStep:0,
 ring:new Float64Array(2048),poles:new Float64Array(4),feedback:0,write:0,filled:0}; }
''' + common('core/voice.h')+common('core/engine.h')
P('build/core.js').write_text(core)
if P('platform/web.html').exists():
    html=P('platform/web.html').read_text(encoding='utf8')
    for key,val in {'BANK':base64.b64encode(blob).decode(),'INDEX':json.dumps(idx),'CORE':core,
        'PANEL':common('platform/panel.h'),'WORKLET':json.dumps(core+P('platform/worklet.js').read_text())}.items():
        html=html.replace('@@'+key+'@@',val)
    P('build/Mutant.html').write_text(html,encoding='utf8')
print('Prepared',len(blob),'bytes for desktop/browser and',len(small),'bytes for AVR')

