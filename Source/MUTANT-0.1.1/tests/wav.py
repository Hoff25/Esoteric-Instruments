import math, pathlib, wave
from array import array
P=pathlib.Path
root=P('playtests/2026-12-21-WT-AM')
def render(src,name,parts,bars):
    raw=array('h',P('build/'+src+'.raw').read_bytes())
    count=bars*76800
    assert len(raw)==count*parts
    blocks=[raw[i*count:(i+1)*count] for i in range(parts)]
    assert len({b.tobytes() for b in blocks})==parts
    def rms(b):return math.sqrt(sum(x*x for x in b)/len(b))
    def peak(b):return max(map(abs,b))
    # One constant gain per take. Preserve the performance and match RMS.
    target=min(32767*10**(-17/20),*(rms(b)*.81*32767/peak(b) for b in blocks))
    out=array('h')
    for i,b in enumerate(blocks):
        scale=target/rms(b)
        for k in range(240):
            b[k]=round(b[k]*k/240)
            b[-1-k]=round(b[-1-k]*k/240)
        pcm=array('h',(round(scale*x) for x in b))
        assert peak(pcm)<27000 and rms(pcm)>1000 and abs(rms(pcm)/target-1)<.01
        print(f'{name} part {i+1} starts {i*count/48000:.1f} s, RMS {20*math.log10(rms(pcm)/32768):.2f} dBFS, peak {peak(pcm)}')
        out.extend(pcm)
    with wave.open(str(root/name),'wb') as f:
        f.setparams((1,2,48000,0,'NONE','NONE'))
        f.writeframes(out.tobytes())
render('demo','Mutant - 150 BPM.wav',4,4)
render('tour','Nine original waves.wav',9,1)
