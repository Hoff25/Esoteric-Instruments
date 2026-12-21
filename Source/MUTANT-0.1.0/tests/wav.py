import wave,pathlib
raw=pathlib.Path('build/demo.raw').read_bytes()
assert len(raw)==1536000
with wave.open('playtests/2026-12-21/Mutant - 150 BPM.wav','wb') as f:
    f.setparams((1,2,48000,0,'NONE','NONE'))
    f.writeframes(raw)
print('16 s mono 48 kHz, 10 bars, no external FX or normalization')
