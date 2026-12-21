// SPDX-License-Identifier: AGPL-3.0-only
onmessage=({data:m})=>{
 try{
  if(m.live){
   const l=new Float32Array(m.count),r=new Float32Array(m.count);
   let pos=0;for(const c of m.live){l.set(c.l,pos);r.set(c.r,pos);pos+=c.l.length}
   const file=VTSessions.wav(l,r,m.rate);
   postMessage({file},[file.buffer]);return;
  }
  const s=m.s;if(m.all)s.slot=0;
  const sr=48000,d=new Rift.Deck(sr,s);d.samples=m.samples;d.solo=m.solo;d.chain=!!m.all;
  const bars=m.sample?1:m.all?s.scenes.reduce((n,q)=>n+q.bars,0):s.scenes[s.slot].bars;
  const n=Math.ceil(sr*240*bars/s.bpm),l=new Float32Array(n),r=new Float32Array(n);
  d.play();for(let j=0;j<n;j+=8192){
   d.render(l.subarray(j,j+8192),r.subarray(j,j+8192));
   if(!(j%524288))postMessage({progress:Math.floor(j/n*100)});
  }
  if(d.fault)throw Error('Render stopped. Check audio.');
  if(m.sample){for(let j=0;j<n;j++)l[j]=(l[j]+r[j])*.5;postMessage({pcm:l,rate:sr},[l.buffer]);return}
  for(let i=0;i<960;i++){l[n-i-1]*=i/960;r[n-i-1]*=i/960}
  const file=VTSessions.wav(l,r,sr);postMessage({file},[file.buffer]);
 }catch(e){postMessage({error:e.message})}
};
