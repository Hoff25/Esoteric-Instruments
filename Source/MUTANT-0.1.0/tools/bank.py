"""Extract only the table bytes from pinned Ross Fish / Moffenzeef CC-BY-NC-SA sources."""
import re, json, pathlib, hashlib
P=pathlib.Path
tables=[]
def add(b):
    tables.append(dict(offset=sum(len(t['bytes']) for t in tables),size=len(b),bytes=b))
for suffix in 'one two three four five six seven eight'.split():
    s=P('build/bell'+suffix+'_int8.h').read_text()
    n=int(re.search(r'NUM_CELLS\s+(\d+)',s)[1])
    rate=int(re.search(r'SAMPLERATE\s+(\d+)',s)[1])
    raw=[int(i) for i in re.findall(r'-?\d+',s.split('{')[1].split('}')[0])]
    print(suffix,n,len(raw),rate,min(raw),max(raw))
    assert rate==16384 and len(raw)==n and -128<=min(raw)<=max(raw)<128
    add(bytes(i+128 for i in raw))
for f,count in [('MOF-MSG-CODE-v2.0-4.6.19',16),('MSG_Wavetable_Amplitude_Modulation',23)]:
    src=P('build/'+f+'.ino').read_text(encoding='utf-8')
    parts=re.findall(r'PROGMEM\s*=\s*\{(.*?)\}',src,re.S)
    assert len(parts)>=count
    for part in parts[:count]:
        b=bytes(int(v,0) for v in re.findall(r'0x[\da-fA-F]+|\d+',part))
        assert len(b) in (226,238,256)
        add(b)
assert len(tables)==47
blob=b''.join(t.pop('bytes') for t in tables)
P('data/voices.pcm').write_bytes(blob)
P('data/index.json').write_text(json.dumps(tables,indent=2))
print('Bank bytes',len(blob),hashlib.sha256(blob).hexdigest())
