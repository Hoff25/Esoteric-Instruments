from pathlib import Path
import base64, json, html, gzip, hashlib, wave
def read(p):return Path(p).read_text(encoding="utf-8-sig")
def bundle(b):return base64.b64encode(gzip.compress(b,compresslevel=7,mtime=0)).decode()
bank=Path("data/material.wav").read_bytes()
assert hashlib.sha256(bank).hexdigest()=="5d09109be678de4a2ab82020ad31784396c01a9b277541f009666977e8ba5b05"
with wave.open("data/material.wav") as f:
    assert (f.getnchannels(),f.getsampwidth(),f.getframerate(),f.getnframes())==(1,2,48000,96*48000)
    offset=bank.index(f.readframes(2048))
page=read("web/index.html")
for token,value in dict(BANK=bundle(bank),PCM=str(offset),PAGE=read("web/page.js"),
    UI=bundle(Path("build/interface.wasm").read_bytes()),DSP=bundle(Path("build/processor.wasm").read_bytes()),
    WORKLET=json.dumps(read("web/worklet.js")),CREDITS=html.escape(read("CREDITS.md")+"\n\n"+read("web/NOTICES.txt"))).items():
    page=page.replace("@@"+token+"@@",value)
assert "@@" not in page
path=Path("../Mutantalist-0.4.0.html")
path.write_text(page,encoding="utf8",newline="\n")
print(path.name,path.stat().st_size,hashlib.sha256(path.read_bytes()).hexdigest())
