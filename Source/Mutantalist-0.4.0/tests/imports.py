from pathlib import Path
import numpy as np,struct
def chunk(tag,b):return tag+struct.pack('<I',len(b))+b+b'\0'*(len(b)%2)
for bits,rate,ch in [(8,22050,1),(16,44100,2),(24,48000,1),(32,96000,2),(33,32000,2)]:
 t=np.arange(rate)/rate
 s=.63*np.sin(440*t*2*np.pi)
 if ch==2:s=np.stack((s,-s*.5),axis=1).reshape(-1)
 if bits==8:d=np.rint(s*127+128).astype('u1').tobytes()
 elif bits==24:d=np.rint(s*8388607).astype('<i4').view('u1').reshape(-1,4)[:,:3].tobytes()
 elif bits==33:
  s[-1]=np.nan;s[-2]=np.inf;d=s.astype('<f4').tobytes()
 else:d=np.rint(s*((1<<(bits-1))-1)).astype('<i'+str(bits//8)).tobytes()
 w=min(bits,32)*ch//8
 fmt=struct.pack('<HHIIHH',3 if bits==33 else 1,ch,rate,rate*w,w,min(bits,32))
 wav=chunk(b'RIFF',b'WAVE'+chunk(b'JUNK',b'x')+chunk(b'fmt ',fmt)+chunk(b'data',d))
 Path(f'build/import-{bits}.wav').write_bytes(wav)
print('Fixtures include padded JUNK, mono/stereo, odd rates, out-of-phase channels, float NaN/Inf')