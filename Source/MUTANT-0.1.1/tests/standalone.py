from pathlib import Path
import subprocess,hashlib
f=Path('playtests/2026-12-21-WT-AM/Mutant.exe').resolve()
print(f,hashlib.sha256(f.read_bytes()).hexdigest(),flush=True)
rc=subprocess.run([str(f),'--probe'],timeout=12).returncode
print('Native probe',rc,{0:'PASS 48k stereo Windows output open, nonzero before mute, Bang, Stop, internal WT AM loop with sub, flanger and AM lock, disarm and close',1:'UI failure',2:'output unavailable',3:'no voice',4:'stop failed',5:'internal failed',6:'second stop failed'}.get(rc,'error'))
raise SystemExit(rc)
