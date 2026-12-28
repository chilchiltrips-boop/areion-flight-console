import test from 'node:test';
import assert from 'node:assert/strict';
import {SerialChannel} from '../web/d4/serial.js';
import {DroneWiFi} from '../web/d4/transport.js';
import {validateD4,d4Board} from '../web/d4/release.js';
import {layout} from '../web/firmware-release.js';
test('USB real streams accept only matching D4 reply and support identity/claim',async()=>{
  const enc=new TextEncoder();let receive;
  const port={async open(){this.readable=new ReadableStream({start(c){receive=c;}});this.writable=new WritableStream({write(bytes){
    const [tag,id,op]=new TextDecoder().decode(bytes).trim().split(',');
    assert.equal(tag,'D4');
    const a={HELLO:'HELLO,4,1,1',INFO:'INFO,AREION_D4,1.0.0,001122334455,0',USBCLAIM:'OWNER,42',USBKEY:'KEY,TestLocalPrivateKey'}[op];
    const reply='D4,'+id+',19,'+Math.trunc(performance.now())+',OK,'+a+'\n';
    receive.enqueue(enc.encode('boot log\r\nD4,999,0,0,OK,IGNORED\n'+reply.slice(0,8)));
    receive.enqueue(enc.encode(reply.slice(8)));
  }});},async close(){this.readable=this.writable=null;}};
  const ch=await new SerialChannel(port).open(),fc=new DroneWiFi(undefined,ch);
  try{await fc.hello();assert.deepEqual(await fc.info(),{version:'1.0.0',device:'001122334455',setupReady:false});
    await fc.claimUSB();assert.equal(fc.owner,42);assert.equal(await fc.usbKey(),'TestLocalPrivateKey');
  }finally{await fc.close();}
  assert.equal(port.readable,null);
});
test('D4 release cannot load an A1 package',()=>{
  const images=Object.fromEntries(Object.entries(layout).map(([k,v])=>[k,{file:k+'.bin',address:v.address,bytes:k==='selector'?v.limit:64,sha256:'0'.repeat(64),md5:'0'.repeat(32)}]));
  const m={schema:1,board:d4Board,protocol:4,chip:'ESP32-C6',flashBytes:0x400000,version:'1.0.0',images};
  assert.equal(validateD4(m),m);assert.throws(()=>validateD4({...m,board:'Areion FC A1'}));
  assert.throws(()=>validateD4({...m,protocol:3}));
});
