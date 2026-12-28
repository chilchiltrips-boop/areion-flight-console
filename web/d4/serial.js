// Ordered, line-framed D4 USB. No flight RC stream is sent over USB.
export class SerialChannel {
  constructor(port){this.port=port;this.pending=new Map();this.tail=Promise.resolve();this.closed=false;}
  async open(){
    await this.port.open({baudRate:115200});
    this.reader=this.port.readable.getReader();this.writer=this.port.writable.getWriter();
    this.reading=this.read();return this;
  }
  async read(){
    const decoder=new TextDecoder();let line='',overflow=false;
    try{
      while(!this.closed){
        const {value,done}=await this.reader.read();if(done)break;
        for(const c of decoder.decode(value,{stream:true})){
          if(c==='\n'){
            if(!overflow){const match=line.match(/^D4,(\d+),/);if(match)this.pending.get(+match[1])?.resolve(line.trim());}
            line='';overflow=false;
          }else if(!overflow){if(line.length>=2048){line='';overflow=true;}else line+=c;}
        }
      }
    }catch(e){if(!this.closed)this.fail(e);}
    finally{this.fail(Error('USB connection closed'));}
  }
  fail(err){for(const p of this.pending.values())p.reject(err);this.pending.clear();}
  exchange(body,id,signal){
    return new Promise((resolve,reject)=>{
      if(this.closed||signal.aborted){reject(Error('USB request cancelled'));return;}
      const done=(fn,v)=>{this.pending.delete(id);signal.removeEventListener('abort',abort);fn(v);};
      const abort=()=>done(reject,Error('USB response timeout'));
      signal.addEventListener('abort',abort,{once:true});
      this.pending.set(id,{resolve:v=>done(resolve,v),reject:e=>done(reject,e)});
      this.tail=this.tail.catch(()=>{}).then(()=>{if(!this.closed&&!signal.aborted)return this.writer.write(new TextEncoder().encode(body+'\n'));}).catch(e=>this.pending.get(id)?.reject(e));
    });
  }
  async close(){
    if(this.closed)return;this.closed=true;this.fail(Error('USB closed'));
    try{await this.reader?.cancel();await this.reading;}catch{}
    try{await this.writer?.abort();}catch{}
    try{this.reader?.releaseLock();}catch{}
    try{this.writer?.releaseLock();}catch{}
    if(this.port.readable||this.port.writable)await this.port.close();
  }
}
