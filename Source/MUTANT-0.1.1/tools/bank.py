"""Rebuild WT AM's 23 original MSG tables and nine original MUTANT cycles."""
from math import sin, cos, tanh, tau
from pathlib import Path
import re, json, hashlib, sys, wave

def cycles():
    # One period, no duplicate endpoint. The signed multiply in WT AM makes the
    # byte bias as important as the spectral shape. Leave room around the wrap.
    def cycle(name, bias, radius, func):
        x=[func(tau*k/238) for k in range(238)]
        mid=(max(x)+min(x))/2
        scale=2*radius/(max(x)-min(x))
        return name,bytes(round(bias+(a-mid)*scale) for a in x)
    yield cycle('HOLLOW',128,78,lambda t: sin(t)+.37*sin(3*t)+.13*sin(5*t))
    yield cycle('RUBBER',128,112,lambda t: sin(t+.93*sin(t-.4)+.27*sin(2*t)))
    yield cycle('REED',134,102,lambda t: tanh(2.1*sin(t)+.74*sin(2*t+.45))+.17*cos(5*t))
    yield cycle('TINE',71,54,lambda t: sin(t)+.42*sin(4*t+.3)+.26*sin(9*t)+.11*sin(17*t))
    yield cycle('VOWEL',128,112,lambda t: .64*sin(t)+.6*sin(3*t+.6*sin(t))+.25*sin(8*t+.4))
    yield cycle('RAZOR',128,121,lambda t: sum(sin(k*t)/k for k in range(1,16)))
    yield cycle('BOTTLE',184,55,lambda t: .84*sin(t)+.42*sin(2*t-1.1)+.22*cos(6*t))
    yield cycle('WIRE',124,119,lambda t: sin(2*t+1.91*sin(3*t))+.42*sin(t+.6)+.2*sin(11*t))
    yield cycle('COIL',128,105,lambda t: sin(t+2.35*sin(t))+.27*cos(7*t+1.04*sin(2*t)))

def originals():
    src=Path('build/MSG_Wavetable_Amplitude_Modulation.ino')
    if '--import' in sys.argv:
        parts=re.findall(r'PROGMEM\s*=\s*\{(.*?)\}',src.read_text(encoding='utf-8'),re.S)
        assert len(parts)>=23
        return [bytes(int(v,0) for v in re.findall(r'0x[\da-fA-F]+|\d+',part)) for part in parts[:23]]
    buf=Path('data/voices.pcm').read_bytes()
    idx=json.loads(Path('data/index.json').read_text())
    return [buf[i['offset']:i['offset']+i['size']] for i in idx[:23]]

base=originals()
assert [len(x) for x in base]==[226 if k in (9,10) else 238 for k in range(23)]
bank=[('AM '+str(i+1).zfill(2),b) for i,b in enumerate(base)]+list(cycles())
assert len(bank)==32 and len({b for _,b in bank})==32
blob=bytearray()
index=[]
for i,(name,b) in enumerate(bank):
    index.append(dict(offset=len(blob),size=len(b),name=name))
    blob.extend(b)
    if i>=23 and '--export' in sys.argv:
        root=Path('playtests/2026-12-21-WT-AM/Original waves')
        root.mkdir(exist_ok=True,parents=True)
        with wave.open(str(root/f'{i+1} {name.title()}.wav'),'wb') as w:
            w.setparams((1,1,16384,0,'NONE','NONE'))
            w.writeframes(b)
meta=json.dumps(index,indent=2)
if '--check' in sys.argv:
    assert Path('data/voices.pcm').read_bytes()==blob
    assert Path('data/index.json').read_text()==meta
else:
    Path('data/voices.pcm').write_bytes(blob)
    Path('data/index.json').write_text(meta)
print('WT AM bank, 23 original MSG + 9 MUTANT cycles',len(blob),'bytes',hashlib.sha256(blob).hexdigest())
