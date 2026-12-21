class MutantProcessor extends AudioWorkletProcessor {
  constructor(options) {
    super();
    const o=options.processorOptions;
    this.s=makeEngine();
    this.pcm=o.pcm;
    this.index=o.index;
    this.port.onmessage=e=>{
      const m=e.data, s=this.s;
      if (m.patch) {
        this.p=m.patch;
        const t=this.index[m.id];
        configure(s,this.p,t.size,t.offset,sampleRate);
      }
      if (m.action===17) bang(s);
      if (m.action===18) silence(s);
      if (m.midi) midi(s,m.midi);
    };
  }
  process(inputs,outputs) {
    const s=this.s, buf=outputs[0][0], info=outputs[1][0], input=inputs[0][0];
    for (let k=0;k<buf.length;k++) {
      if (s.armed && s.source===3) pulse(s,input ? input[k] : 0,this.p.threshold);
      buf[k]=sample(s,this.pcm);
      // Local control signal on a separate, inaudible output. No audio-thread messages.
      info[k]=(s.v.active ? (1+(s.v.pos>>14))/65536 : 0)+(s.pulseFlash ? 1 : 0)+(s.timeout ? 2 : 0);
    }
    return true;
  }
}
registerProcessor("mutant",MutantProcessor);
