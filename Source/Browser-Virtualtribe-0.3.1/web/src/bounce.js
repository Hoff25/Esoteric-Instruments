// SPDX-License-Identifier: AGPL-3.0-only
// Dedicated offline renderer, also used in the regression suite.
function bounce({session,bank,kind,bars,tail},tell=()=>{}){
 const hz=48000, files=[], names=['01 Kick','6A Open hat','6B Closed hat','S1 Bass','02 Snare','S2 Answer'];
 const codec=VTSessions, e=new VTProcessorCore(hz);
 codec.validate(session,bank);
 if(![1,2,4,8,16].includes(bars))throw Error('Choose a supported export length.');
 const frames=Math.round(bars*2400*hz/session.tempo),t=tail?2*hz:0;
 const original=session.mute.slice();
 const audio=(shot=-1,duration=frames)=>{
    const total=duration+(shot<0?t:0);
    const l=new Float32Array(total),r=new Float32Array(total);
    e.load(session,bank);
    if(shot<0)e.start();else e.preview(shot);
    e.render(l.subarray(0,duration),r.subarray(0,duration));
    if(shot<0&&t){e.tail();e.render(l.subarray(duration),r.subarray(duration));
      for(let j=0;j<240;j++){l[total-1-j]*=j/240;r[total-1-j]*=j/240}}
    if(e.status().fault)throw Error('Audio fault during export.');
    let last=total;if(shot>=0){
        while(last&&Math.abs(l[last-1])<.5/8388607&&Math.abs(r[last-1])<.5/8388607)last--;
        if(!last)throw Error(names[shot]+' is silent. Check sample assignment and gain.');
        last=Math.min(total,last+240);
    }
    return codec.wav(l.subarray(0,last),r.subarray(0,last),hz);
 };
 if(kind==='mix')return audio();
 if(kind==='stems'){
    for(let id=0;id<6;id++){
      tell('Rendering '+names[id]);session.mute=original.map((_,k)=>Number(k!==id));
      files.push({name:names[id]+'.wav',data:audio()});
    }
 }else if(kind==='kit'){
    let map=['Virtualtribe 0.3.1 / A and B / 48 kHz stereo PCM24','Drums at level 80 with insert and tube. Source files are mono session PCM.'];
    let used=new Set();session.trim=0;
    for(let slot=0;slot<2;slot++){
      session.slot=slot;const p=session.patterns[slot];
      for(const id of [0,4,1,2]){
        const snd=p.sound[id],key=(slot?'B ':'A ')+names[id],sample=bank[snd.source-13];
        tell('Rendering '+key);
        session.mute=original.map((_,k)=>Number(k!==id));
        snd.delay=0;snd.room=0;p.level[id]=80;p.accent[id]=0;p.roll[id]=0;
        if(snd.source>=13){if(!sample)throw Error('Relink the missing sample on '+key);used.add(snd.source)}
        const seconds=snd.source?(sample?sample.pcm.length/sample.rate:1)*2**(-snd.pitch/12):1.8;
        files.push({name:key+'.wav',data:audio(id,Math.ceil(hz*(seconds+.5)))});
        map.push(key+'.wav    '+(sample?sample.name+' (Source-'+snd.source+'.wav)':'Factory '+snd.source)+'    '+JSON.stringify(snd));
      }
    }
    for(const id of used){
      const o=bank[id-13],a=new Uint8Array(58+4*o.pcm.length),v=new DataView(a.buffer);
      const put=(p,k)=>{for(let i=0;i<k.length;i++)a[p+i]=k.charCodeAt(i)},u=(p,x)=>v.setUint32(p,x,true);
      put(0,'RIFF');u(4,a.length-8);put(8,'WAVEfmt ');u(16,18);u(20,65539);u(24,o.rate);u(28,4*o.rate);u(32,32*65536+4);
      put(38,'fact');u(42,4);u(46,o.pcm.length);put(50,'data');u(54,o.pcm.length*4);
      for(let i=0;i<o.pcm.length;i++)v.setFloat32(58+i*4,o.pcm[i],true);
      files.push({name:'Source-'+id+'.wav',data:a});
    }
    files.push({name:'Sample set.txt',data:map.join('\r\n')});
 }else throw Error('Unknown export.');
 return codec.zip(files);
}
self.onmessage=({data})=>{
 try{const bytes=bounce(data,progress=>self.postMessage({progress}));self.postMessage({bytes},[bytes.buffer])}
 catch(e){self.postMessage({error:e.message})}
};