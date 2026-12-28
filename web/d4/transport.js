// DroneWiFiTelemetry 4.0.0 | Browser ES module. Serve on the same origin as /v4.
export const schema={"version":4,"groups":{"SOURCE":[{"name":"inputSource","default":2,"min":1,"max":2,"integer":true}],"MODE":[{"name":"apFlightMode","default":1,"min":1,"max":2,"integer":true}],"PID":[{"name":"PRateRoll","default":1,"min":0,"max":10,"integer":false},{"name":"PRatePitch","default":1,"min":0,"max":10,"integer":false},{"name":"PRateYaw","default":1,"min":0,"max":10,"integer":false},{"name":"IRateRoll","default":5,"min":0,"max":50,"integer":false},{"name":"IRatePitch","default":5,"min":0,"max":50,"integer":false},{"name":"IRateYaw","default":5,"min":0,"max":50,"integer":false},{"name":"DRateRoll","default":0.019,"min":0,"max":0.25,"integer":false},{"name":"DRatePitch","default":0.019,"min":0,"max":0.25,"integer":false},{"name":"DRateYaw","default":0,"min":0,"max":0.25,"integer":false},{"name":"PAngleRoll","default":2,"min":0,"max":15,"integer":false},{"name":"PAnglePitch","default":2,"min":0,"max":15,"integer":false},{"name":"IAngleRoll","default":0,"min":0,"max":20,"integer":false},{"name":"IAnglePitch","default":0,"min":0,"max":20,"integer":false},{"name":"DAngleRoll","default":0,"min":0,"max":1,"integer":false},{"name":"DAnglePitch","default":0,"min":0,"max":1,"integer":false}],"STICK":[{"name":"angleScale","default":0.15,"min":0.01,"max":0.15,"integer":false},{"name":"rateScale","default":0.15,"min":0.01,"max":0.5,"integer":false},{"name":"yawScale","default":0.15,"min":0.01,"max":0.5,"integer":false},{"name":"modeBlendSeconds","default":0.3,"min":0.05,"max":2,"integer":false}],"RX":[{"name":"flightModeChannel","default":5,"min":5,"max":8,"integer":true},{"name":"modeLow","default":1400,"min":1000,"max":1499,"integer":true},{"name":"modeHigh","default":1600,"min":1501,"max":2000,"integer":true},{"name":"ppmTimeoutMs","default":100,"min":50,"max":500,"integer":true},{"name":"apTimeoutMs","default":100,"min":60,"max":300,"integer":true},{"name":"reverse1","default":0,"min":0,"max":1,"integer":true},{"name":"reverse2","default":0,"min":0,"max":1,"integer":true},{"name":"reverse3","default":0,"min":0,"max":1,"integer":true},{"name":"reverse4","default":0,"min":0,"max":1,"integer":true},{"name":"reverse5","default":0,"min":0,"max":1,"integer":true},{"name":"reverse6","default":0,"min":0,"max":1,"integer":true},{"name":"reverse7","default":0,"min":0,"max":1,"integer":true},{"name":"reverse8","default":0,"min":0,"max":1,"integer":true}],"ARMING":[{"name":"armHoldMs","default":5000,"min":1000,"max":15000,"integer":true},{"name":"disarmHoldMs","default":1000,"min":100,"max":5000,"integer":true},{"name":"autoDisarmMs","default":15000,"min":1000,"max":120000,"integer":true},{"name":"throttleLow","default":1050,"min":1000,"max":1100,"integer":true},{"name":"yawRight","default":1900,"min":1700,"max":2000,"integer":true},{"name":"yawLeft","default":1100,"min":1000,"max":1300,"integer":true},{"name":"yawNeutralBand","default":100,"min":10,"max":150,"integer":true},{"name":"throttleMovement","default":20,"min":1,"max":100,"integer":true}],"ACCEL":[{"name":"offsetX","default":-0.04,"min":-0.5,"max":0.5,"integer":false},{"name":"offsetY","default":0.02,"min":-0.5,"max":0.5,"integer":false},{"name":"offsetZ","default":0.17,"min":-0.5,"max":0.5,"integer":false}]},"live":["ch1","ch2","ch3","ch4","ch5","ch6","ch7","ch8","source","mode","angleMode","angleWeight","blendSeconds","activeSource","armed","valid","ageMs","armReady","armHoldMs","disarmHoldMs","idleMs","reason","imuHealthy","rateRoll","ratePitch","rateYaw","accX","accY","accZ","angleRoll","anglePitch","kalmanRoll","kalmanPitch","m1","m2","m3","m4","dtUs","overruns","gyroState","gyroSamples","biasRoll","biasPitch","biasYaw","escState","escPending","storageOK","appliedRevision","loopSampleMs","failsafe"]};
const now=()=>Math.trunc(performance.now());
export class DroneWiFi {
  constructor(endpoint='http://192.168.4.1/v4',channel=null){
    this.channel=channel;this.kind=channel?'usb':'wifi';
    this.endpoint=endpoint;this.id=0;this.boot=0;this.delta=0;this.owner=0;
    this.nonce=crypto.getRandomValues(new Uint32Array(1))[0]||1;
    this.seq=0;this.rc=0;
  }
  async request(...args){
    const id=++this.id;
    const body=['D4',id,...args].join(',');
    if(body.length>511)throw Error('Packet too large');
    const ac=new AbortController(), t0=now();
    const timer=setTimeout(()=>ac.abort(),args[0]==='RC'?90:1500);
    try{
      let raw;
      if(this.channel)raw=await this.channel.exchange(body,id,ac.signal);
      else{
        const res=await fetch(this.endpoint,{method:'POST',headers:{'X-DWT':'4','Content-Type':'text/plain'},body,signal:ac.signal,cache:'no-store',targetAddressSpace:'local'});
        if(!res.ok)throw Error('HTTP '+res.status);raw=await res.text();
      }
      const [tag,rid,boot,clock,result,...data]=raw.split(',');
      if(tag!=='D4'||+rid!==id||!/^\d+$/.test(boot??'')||!/^\d+$/.test(clock??''))throw Error('Invalid FC reply');
      if(this.boot&&this.boot!==+boot){this.owner=0;this.boot=0;throw Error('FC_REBOOTED');}
      this.boot=+boot;
      if(now()-t0<100)this.delta=+clock-((t0+now())/2);
      if(result!=='OK'){
        if(data[0]==='SESSION')this.owner=0;
        throw Error(data[0]||'FC error');
      }
      return data;
    }finally{clearTimeout(timer);}
  }
  async hello(){
    const a=await this.request('HELLO');
    if(a[0]!=='HELLO'||+a[1]!==4)throw Error('Incompatible protocol');
    return {version:4,generation:+a[2],escPin:!!+a[3]};
  }
  async info(){
    const a=await this.request('INFO');
    if(a[0]!=='INFO'||a[1]!=='AREION_D4'||!/^\d+\.\d+\.\d+$/.test(a[2])||!a[3])throw Error('Invalid firmware identity');
    return {version:a[2],device:a[3],setupReady:a[4]==='1'};
  }
  async claimUSB(){
    if(!this.channel)throw Error('USB required');
    if(!this.boot)await this.hello();
    const a=await this.request('USBCLAIM',this.boot,this.nonce);
    if(a[0]!=='OWNER'||!+a[1])throw Error('Invalid owner');if(+a[1]!==this.owner)this.seq=this.rc=0;this.owner=+a[1];
  }
  async usbKey(){if(!this.channel)throw Error('USB required');const a=await this.request('USBKEY');if(a[0]!=='KEY')throw Error('No device key');return a[1];}
  async close(){await this.channel?.close();}
  async claim(key){
    if(!this.boot)await this.hello();
    if(!key||!/^[-!#-+./0-9:;<=>?@A-Z\[\]_^a-z{|}~]+$/.test(key)||key.includes(','))throw Error('Enter the edit key');
    const a=await this.request('CLAIM',this.boot,this.nonce,key);
    if(a[0]!=='OWNER')throw Error('Invalid owner');
    if(+a[1]!==this.owner)this.seq=this.rc=0;
    this.owner=+a[1];
  }
  write(op,...data){
    if(!this.owner)throw Error('CLAIM_REQUIRED');
    return this.request(op,this.owner,op==='RC'?++this.rc:++this.seq,Math.trunc(now()+this.delta)>>>0,...data);
  }
  keep(){return this.write('KEEP');}
  async release(){await this.write('RELEASE');this.owner=0;}
  async live(){
    const [op,...a]=await this.request('LIVE');
    if(op!=='LIVE'||a.length!==schema.live.length||a.some(v=>v===''||!Number.isFinite(+v)))throw Error('Invalid live record');
    return Object.fromEntries(schema.live.map((k,i)=>[k,+a[i]]));
  }
  async get(group){
    const fields=schema.groups[group];
    const [op,name,rev,...a]=await this.request('GET',group);
    if(op!=='GROUP'||name!==group||a.length!==fields.length||!/^\d+$/.test(rev)||a.some(v=>v===''||!Number.isFinite(+v)))throw Error('Invalid group');
    return {group,revision:+rev,values:Object.fromEntries(fields.map((f,i)=>[f.name,Math.fround(+a[i])===Math.fround(f.max)?f.max:Math.fround(+a[i])===Math.fround(f.min)?f.min:+a[i]]))};
  }
  async save({group,revision,values}){
    const fields=schema.groups[group];
    if(Object.keys(values).length!==fields.length)throw Error('Group field count');
    const nums=fields.map(f=>{
      const x=values[f.name];
      if(!Number.isFinite(x)||x<f.min||x>f.max||(f.integer&&!Number.isInteger(x)))throw Error('Check '+f.name);
      return x;
    });
    const [op,name,rev]=await this.write('SAVE',group,revision,...nums);
    if(op!=='SAVED'||name!==group)throw Error('Save unconfirmed');
    const verify=await this.get(group);
    if(verify.revision!==+rev||fields.some((f,i)=>Math.abs(verify.values[f.name]-nums[i])>1e-9+Math.abs(nums[i])*1e-6))
      throw Error('Readback failed');
    return verify;
  }
  control(ch){
    if(ch.length!==8||!ch.every(v=>Number.isInteger(v)&&v>=1000&&v<=2000))throw Error('Check CH1–CH8');
    return this.write('RC',...ch);
  }
  action(action,...args){return this.write('ACT',action,...args);}
}
