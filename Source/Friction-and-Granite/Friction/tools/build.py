"""Build the single-file player from the same arithmetic as the C++17 offline bench."""
from pathlib import Path as P
import base64, re, json, shutil, sys, hashlib

src=P('core/friction.h').read_text(encoding='utf-8')
declarations=src.split("struct Voice {")[1].split("\n};")[0].strip().splitlines()
fields=[]
for declaration in declarations:
    m=re.fullmatch(r"\s*double (\w+)(?:\[(\d+)\]\{\}| = ([0-9.]+));",declaration)
    if not m: raise ValueError(declaration)
    value="new Float64Array("+m[2]+")" if m[2] else m[3]
    fields.append(m[1]+":"+value)
core="function makeVoice(){return {"+",".join(fields)+"};}\n"
code=src.split("// BEGIN SHARED")[1].split("// END SHARED")[0]
def fn(m):
    args=",".join(arg.split()[-1] for arg in m[2].split(',') if arg)
    return 'function '+m[1]+'('+args+')'
code=re.sub(r'inline (?:void|double) (\w+)\(([^)]*)\)',fn,code)
code=re.sub(r'\b(int|double|bool) ', 'let ',code)
code=re.sub(r'\b(exp|floor|abs|sin|cos|sqrt)\(',r'Math.\1(',code)
code=code.replace('int(Math.floor(', '(Math.floor(')
core+=code
P('out').mkdir(exist_ok=True)
lengths=[clip['length'] for clip in json.loads(P('web/bank.json').read_text())['clips']]
# Carry the original player audio through the build without a separate bank file.
player=P('../../../Latest/Browser/Friction-r3a.html')
m=re.search(r"const s=atob\('([A-Za-z0-9+/=]+)'\)",player.read_text(encoding='utf8'))
if not m: raise ValueError('Player audio missing')
packed=base64.b64decode(m[1],validate=True)
if hashlib.sha256(packed).hexdigest()!='8c44b6d0c492379caea089314bbe0d4b8ded0774b120081857ee9c3d5d98c660':
    raise ValueError('Unexpected player audio')
assert len(lengths)==3 and sum(lengths)*2==len(packed)
P('out/lengths.h').write_text('constexpr int sizes[3]={'+','.join(map(str,lengths))+'};\n')
P('out/voice.js').write_text(core,encoding='utf8')
if '--core' in sys.argv: sys.exit()
worklet=core+P('web/audio.js').read_text(encoding='utf-8')
zones=code[:code.index("function clearVoice")]
html=P('web/panel.html').read_text(encoding='utf8')
html=html.replace('@@WORKLET@@',json.dumps(worklet)).replace('@@ZONES@@',zones).replace('@@SCRIPT@@',P('web/controls.js').read_text(encoding='utf8'))
html=html.replace('@@PCM@@',base64.b64encode(packed).decode()).replace('@@LEN@@',json.dumps(lengths))
assert '@@' not in html
p=P("out/Friction.html")
p.write_text(html,encoding="utf-8",newline="\n")
print("Player",p,hashlib.sha256(p.read_bytes()).hexdigest())
