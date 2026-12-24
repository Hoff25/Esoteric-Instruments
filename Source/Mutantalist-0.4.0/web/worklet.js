class Mutantalist extends AudioWorkletProcessor {
  constructor({processorOptions:{module,pcm,seed}}){
    super();
    const api=this.api=new WebAssembly.Instance(module,{wasi_snapshot_preview1:{fd_close:()=>8,fd_write:()=>8,fd_seek:()=>8}}).exports;
    api._initialize();
    const mem=api.memory.buffer;
    new Uint8Array(mem,api.bankBuffer(),pcm.byteLength).set(new Uint8Array(pcm));
    api.init(seed);
    this.left=new Float32Array(mem,api.leftBuffer(),2048);
    this.right=new Float32Array(mem,api.rightBuffer(),2048);
    this.input=new Float32Array(mem,api.inputBuffer(),2048);
    this.info=new Float32Array(mem,api.reading(),8);
    this.port.onmessage=({data})=>{
      if(data.midi){api.clockIn(data.midi);return;}
      if(data.clip)new Uint8Array(mem,api.sampleBuffer(),data.clip.byteLength).set(new Uint8Array(data.clip));
      new Uint8Array(mem,api.packet(),data.patch.byteLength).set(new Uint8Array(data.patch));
      api.send(data.action,data.custom,data.serial);
    };
  }
  process(ins,outs){
    const n=outs[0][0].length, input=ins[0][0];
    if(input)this.input.set(input);
    this.api.audio(n,!!input);
    const l=outs[0][0],r=outs[0][1],meter=outs[1][0];
    for(let i=0;i<n;++i){l[i]=this.left[i];r[i]=this.right[i];meter[i]=this.info[i&7];}
    return true;
  }
}
registerProcessor("mutantalist",Mutantalist);
