class FrictionProcessor extends AudioWorkletProcessor {
  static get parameterDescriptors() {
    return ['speed','pressure','body','size','grit','level','gate','reset'].map(name=>({
      name, automationRate:'k-rate', defaultValue:0, minValue:0, maxValue:name==='reset'?65535:1
    }));
  }
  constructor(options) {
    super();
    this.bank=options.processorOptions.bank;
    this.v=makeVoice();
    this.sequence=0;
  }
  process(inputs,outputs,p) {
    const out=outputs[0][0];
    const x=p.speed[0], y=p.pressure[0], m=p.body[0], s=p.size[0], g=p.grit[0], vol=p.level[0];
    const key=p.gate[0], seq=p.reset[0];
    // Preserve a stop even if a fresh press arrives in the same quantum.
    let gate=this.sequence===seq?key:-1;
    this.sequence=seq;
    for(let i=0;i<out.length;i++){
      out[i]=sample(this.v,this.bank,sampleRate,x,y,m,s,g,vol,gate);
      gate=key;
    }
    return true;
  }
}
registerProcessor("friction",FrictionProcessor);
