import test from 'node:test';
import assert from 'node:assert/strict';
import {DroneWiFi,schema} from '../web/d4/transport.js';
import {Capture,defaults,equal,neutral} from '../web/d4/model.js';

test('original PID and additive offsets are the D4 defaults',()=>{
  assert.deepEqual(Object.values(defaults('PID')),[1,1,1,5,5,5,.019,.019,0,2,2,0,0,0,0]);
  assert.deepEqual(Object.values(defaults('ACCEL')),[-.04,.02,.17]);
  assert.equal(defaults('SOURCE').inputSource,2);
  assert.equal(neutral({...defaults('RX'),reverse3:1})[2],2000);
});
test('PPM evidence uses distinct samples and corrected pulse values',()=>{
  const c=new Capture();const l={valid:1,activeSource:2,armed:0,ch1:1500,ch2:1500,ch3:1008,ch4:1500,ch5:1000,ch6:2000,ch7:1500,ch8:1500};
  for(let i=0;i<20;i++)c.sample({...l,loopSampleMs:i*100});
  assert.ok(c.center(defaults('ARMING')));
  assert.equal(c.sample({...l,loopSampleMs:1900}),false);
  assert.equal(c.sample({...l,loopSampleMs:2000,armed:1}),false);
  c.reset();for(let i=0;i<30;i++)c.sample({...l,loopSampleMs:i*100,ch1:i%2?1000:2000,ch2:i%2?1000:2000,ch3:i%2?1000:2000,ch4:i%2?1000:2000});
  assert.ok(c.endpoints());
});
test('D4 request validation, full group save/readback, seq streams and reboot',async t=>{
  const original=globalThis.fetch; t.after(()=>globalThis.fetch=original);
  const saved=defaults('PID');let rev=0,boot=14,writeSeq=[],rcSeq=[];
  globalThis.fetch=async(url,{body})=>{
    assert.equal(url,'http://192.168.4.1/v4');
    const [tag,id,op,...a]=body.split(',');assert.equal(tag,'D4');let out;
    if(op==='HELLO')out='OK,HELLO,4,1,1';
    else if(op==='CLAIM')out='OK,OWNER,42';
    else if(op==='SAVE'){writeSeq.push(+a[1]);assert.equal(a[3],'PID');assert.equal(+a[4],rev);schema.groups.PID.forEach((f,i)=>saved[f.name]=+a[i+5]);rev++;out='OK,SAVED,PID,'+rev+','+Object.values(saved);}
    else if(op==='GET')out='OK,GROUP,PID,'+rev+','+Object.values(saved);
    else if(op==='RC'){rcSeq.push(+a[1]);assert.equal(a.length,11);out='OK,RC';}
    else if(op==='KEEP'){writeSeq.push(+a[1]);out='OK,KEPT';}
    else if(op==='LIVE')out='OK,LIVE,'+schema.live.map(()=>0).join(',');
    else throw Error(op);
    return new Response(['D4',id,boot,Math.trunc(performance.now()),out].join(','));
  };
  const x=new DroneWiFi();await x.hello();await x.claim('TestLocalD4Secret');
  const g=await x.get('PID');g.values.PRateRoll=1.1;
  const result=await x.save(g);assert.ok(equal('PID',result.values,g.values));assert.equal(result.revision,1);
  await x.control(neutral(defaults('RX')));await x.keep();await x.control(neutral(defaults('RX')));
  assert.deepEqual(writeSeq,[1,2]);assert.deepEqual(rcSeq,[1,2]);
  assert.equal((await x.live()).armed,0);boot++;await assert.rejects(x.live(),/FC_REBOOTED/);assert.equal(x.owner,0);
});

test('PPM classroom practice completion does not require numeric target or a loss observation',async()=>{
  const {ppmPracticeIssue}=await import('../web/d4/model.js');
  const live={valid:1,activeSource:2,armed:0,ch1:1600,ch2:1450,ch3:1060,ch4:1500,ch5:1000,ch6:2000,ch7:1500,ch8:1500};
  const centers=new Capture(), endpoints=new Capture();
  assert.equal(centers.practiced(),false);
  centers.sample({...live,loopSampleMs:1});
  endpoints.sample({...live,loopSampleMs:2});
  assert.equal(centers.practiced(),true);
  assert.equal(endpoints.practiced(),true);
  assert.equal(centers.center(defaults('ARMING')),false);
  assert.equal(endpoints.endpoints(),false);
  const inputs={fresh:true,live,centerDone:centers.practiced(),endpointsDone:endpoints.practiced(),directions:true,modes:new Set([1,2])};
  // Reproduce the reported blockage: no RX loss event, yet valid current PPM.
  assert.equal(ppmPracticeIssue({...inputs,lossSeen:false}),'');
  assert.match(ppmPracticeIssue({...inputs,endpointsDone:false}),/practice/);
  assert.match(ppmPracticeIssue({...inputs,directions:false}),/directions/);
  assert.match(ppmPracticeIssue({...inputs,modes:new Set([1])}),/Angle and Rate/);
  assert.match(ppmPracticeIssue({...inputs,live:{...live,valid:0}}),/PPM receiver/);
  assert.match(ppmPracticeIssue({...inputs,live:{...live,armed:1}}),/disarmed/);
  assert.match(ppmPracticeIssue({...inputs,fresh:false}),/PPM receiver/);
});

test('ESC calibration is last, after PID and verified settings saves',async()=>{
  const {wizardSteps,transmitterSteps,escSchedulingAllowed}=await import('../web/d4/model.js');
  assert.equal(transmitterSteps.length,7);
  assert.ok(!transmitterSteps.some(s=>/loss/i.test(s)));
  assert.equal(wizardSteps.at(-1),'ESC calibration');
  assert.equal(wizardSteps.at(-2),'Review & save');
  assert.equal(wizardSteps.at(-3),'Flight modes & PID');
  const ctx={allSaved:true,inWizard:true,finalStep:true,receiptMatches:true,setupReady:false};
  assert.equal(escSchedulingAllowed(ctx),true);
  assert.equal(escSchedulingAllowed({...ctx,finalStep:false}),false);
  assert.equal(escSchedulingAllowed({...ctx,receiptMatches:false}),false);
  assert.equal(escSchedulingAllowed({...ctx,allSaved:false}),false);
  assert.equal(escSchedulingAllowed({...ctx,inWizard:false,setupReady:false}),false);
  assert.equal(escSchedulingAllowed({...ctx,inWizard:false,setupReady:true}),true);
});
