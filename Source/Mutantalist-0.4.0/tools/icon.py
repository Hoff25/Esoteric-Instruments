"""Compile the six sloping panel stripes into a Win32 multiresolution icon."""
from struct import pack
from pathlib import Path
sizes=[16,24,32,48,64]
header=pack('<HHH',0,1,len(sizes))
offset=6+16*len(sizes)
data=b''
for n in sizes:
    buf=pack('<IiiHHIIiiII',40,n,2*n,1,32,0,4*n*n,0,0,0,0)
    for row in reversed(range(n)):
        for col in range(n):
            x=(col+.5)/n
            y=(row+.5)/n
            u=x+.4*(y-.5)-.2
            outside=max(0,abs(x-.5)-.34)**2+max(0,abs(y-.5)-.34)**2>.16**2
            rgba=(0,0,0,0) if outside else (255,96,39,255) if .23<y<.77 and 0<u<.60 and (u*10)%1<.70 else (32,36,31,255)
            r,g,b,a=rgba
            buf+=bytes([b,g,r,a])
    buf+=bytes(((n+31)//32)*4*n)
    header+=pack('<BBBBHHII',n,n,0,0,1,32,len(buf),offset)
    offset+=len(buf)
    data+=buf
Path('build/mutant.ico').write_bytes(header+data)
