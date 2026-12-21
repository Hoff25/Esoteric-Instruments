// SPDX-License-Identifier: AGPL-3.0-only
// Only the MessagePort handler sends snapshots. The sample loop does no UI work.
class VirtualtribeAudio extends AudioWorkletProcessor{
 constructor(){super();this.core=new VTProcessorCore(sampleRate);this.port.onmessage=e=>{
   const {cmd,args,tag}=e.data;
   try{if(cmd==='status')this.port.postMessage({tag,state:this.core.status()});
   else if(cmd==='meet'){const beats=this.core.meet(...args);this.port.postMessage({tag,beats})}
   else this.core[cmd](...args)}
   catch(error){this.port.postMessage({tag,error:error.message})}
 }}
 process(inputs,outputs){this.core.render(outputs[0][0],outputs[0][1]);return true}
}
registerProcessor('virtualtribe-031',VirtualtribeAudio);