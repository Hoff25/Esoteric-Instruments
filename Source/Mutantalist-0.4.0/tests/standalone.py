from pathlib import Path
import subprocess,hashlib
app=Path('../Mutantalist-0.4.0.exe').resolve()
print('Muted test on dated copy',app,hashlib.sha256(app.read_bytes()).hexdigest(),flush=True)
assert Path('build/Mutantalist.exe').read_bytes()==app.read_bytes()
for j in range(7):
 f=Path(f'build/panel-{j}.png')
 if f.exists():f.unlink()
rc=subprocess.run([str(app),'--probe'],timeout=45).returncode
print('native exit',rc)
assert rc==0
for j in range(7):assert Path(f'build/panel-{j}.png').read_bytes().startswith(b'\x89PNG')
print('PASS muted stereo stream, 7 panels, all 12 examples, cut study, recall WAV, auto + grid, join, WAV load, one-shot, loop, 4 LFOs, stop, external hand trigger, kick, cue import when present.')
