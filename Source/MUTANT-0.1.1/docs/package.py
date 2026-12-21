from pathlib import Path as P
import hashlib, json, shutil, wave, zipfile
root=P('playtests/2026-12-21-WT-AM')
sha=lambda b:hashlib.sha256(b).hexdigest()
log=sorted(P('docs/logs').glob('*-wt-suite*.log'))[-1]
evidence=log.read_text(encoding='utf-8-sig')
assert evidence.rstrip().endswith('exit 0'),log
for doc in ['README.md','CREDITS.md']:
    shutil.copyfile(doc,root/doc)
files={}
for n in ['Mutant.exe','Mutant.html','Mutant - 150 BPM.wav','Nine original waves.wav']:
    f=root/n
    h=sha(f.read_bytes())
    assert h in evidence
    print(h,n)
    files[n]=f
for doc in ['README.md','CREDITS.md']:
    files[doc]=root/doc
idx=json.loads(P('data/index.json').read_text())
raw=P('data/voices.pcm').read_bytes()
for i,table in enumerate(idx[23:],24):
    n=f"Original waves/{i} {table['name'].title()}.wav"
    with wave.open(str(root/n),'rb') as w:
        assert (w.getframerate(),w.getnchannels(),w.getsampwidth(),w.getnframes())==(16384,1,1,238)
        assert w.readframes(238)==raw[table['offset']:table['offset']+238]
    files[n]=root/n
print('PASS nine original single cycles match the player data')
for n in ['core','data','platform','tests','tools']:
    for f in P(n).iterdir():
        if f.is_file():
            assert sha(f.read_bytes()).upper() in evidence,f
            files['Source/'+f.as_posix()]=f
for name in ['BUILD.md','CREDITS.md','README.md','check.ps1','docs/package.py']:
    files['Source/'+name]=P(name)
for name in ['docs/package.py','check.ps1']:
    assert sha(P(name).read_bytes()).upper() in evidence
for t in ('panel-live','native'):
    files['Source/docs/'+t+'.png']=P('build/'+t+'.png')
for f in P('docs/logs').glob('*-wt-*.log'):
    if 'package' not in f.name:files['Source/'+f.as_posix()]=f
manifest=''.join(sha(f.read_bytes())+'  '+n+'\n' for n,f in sorted(files.items()))
path=P('Mutant-0.1.1-WT-AM-Playtest.zip')
with zipfile.ZipFile(path,'w',zipfile.ZIP_DEFLATED,compresslevel=9) as z:
    for n,f in sorted(files.items()):z.write(f,n)
    z.writestr('SHA256SUMS.txt',manifest)
with zipfile.ZipFile(path) as z:
    assert z.testzip() is None and len(z.namelist())==len(files)+1
    assert z.read('SHA256SUMS.txt')==manifest.encode('utf8')
    for n,f in files.items():assert z.read(n)==f.read_bytes()
print('PASS archive CRC, manifest, players, two demos, samples and matching source',len(files),'files plus manifest')
print(path,path.stat().st_size,sha(path.read_bytes()))
