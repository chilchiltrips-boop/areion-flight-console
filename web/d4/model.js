import {schema} from './transport.js';
export const groups=Object.keys(schema.groups);
export const defaults=g=>Object.fromEntries(schema.groups[g].map(f=>[f.name,f.default]));
export const equal=(g,a,b)=>schema.groups[g].every(f=>Number.isFinite(a[f.name])&&Number.isFinite(b[f.name])&&Math.abs(a[f.name]-b[f.name])<=1e-9+Math.abs(b[f.name])*1e-6);
export const lowRaw=rx=>rx.reverse3?2000:1000;
export const neutral=rx=>[1500,1500,lowRaw(rx),1500,1000,1500,1500,1500];
export const pinNames=['Roll','Pitch','Throttle','Yaw','AUX 1','AUX 2','AUX 3','AUX 4'];
export const modeName=v=>v===1?'ANGLE · cascade':v===2?'RATE':'—';
export const sourceName=v=>v===1?'Wi-Fi AP':v===2?'PPM':'None';
export const escName=v=>['Off','Waiting for confirmation','Reserved','Complete','Aborted','Failed','Scheduled'][v]??'Unknown';
export class Capture {
  constructor(){this.reset();}
  reset(){this.min=Array(8).fill(Infinity);this.max=Array(8).fill(-Infinity);this.sum=Array(8).fill(0);this.count=0;this.last=null;this.first=null;}
  sample(l){if(!l.valid||l.activeSource!==2||l.armed||l.loopSampleMs===this.last)return false;
    const a=Array.from({length:8},(_,i)=>l['ch'+(i+1)]);
    if(a.some(v=>!Number.isFinite(v)||v<850||v>2150))return false;
    if(this.first===null)this.first=l.loopSampleMs;
    this.last=l.loopSampleMs;this.count++;
    a.forEach((v,i)=>{this.min[i]=Math.min(this.min[i],v);this.max[i]=Math.max(this.max[i],v);this.sum[i]+=v;});return true;
  }
  practiced(){return this.count>0;}
  center(arm){if(this.count<15||((this.last-this.first)>>>0)<1500)return false;
    return [0,1,3].every(i=>Math.abs(this.sum[i]/this.count-1500)<=60&&this.max[i]-this.min[i]<=40)&&this.max[2]<=arm.throttleLow;}
  endpoints(){return this.count>=20&&[0,1,2,3].every(i=>this.min[i]<=1100&&this.max[i]>=1900);}
}

// Training captures are browser-only. Numeric accuracy is feedback, not an
// endpoint/center normalization or NVS write. The operational settings and
// current receiver link are checked separately in the wizard.
export function ppmPracticeIssue({fresh,live,centerDone,endpointsDone,directions,modes}){
  if(!fresh||!live?.valid||live.activeSource!==2||live.armed)return 'Connect a valid disarmed PPM receiver.';
  if(!centerDone||!endpointsDone)return 'Complete center and endpoint practice.';
  if(!directions)return 'Confirm the corrected Roll, Pitch, Throttle and Yaw directions.';
  if(!modes.has(1)||!modes.has(2))return 'Observe both Angle and Rate using the configured mode switch.';
  return '';
}

// The last setup page is ESC calibration; restart/readback stays on that page.
export const wizardSteps=Object.freeze(['Connection & safety','Hardware','IMU calibration','Input source','Transmitter setup','Flight modes & PID','Review & save','ESC calibration']);
export const transmitterSteps=Object.freeze(['Receiver link','Stick centers','Stick endpoints','Channel direction','Mode switch','Arming & timeouts','Verify input']);
export function escSchedulingAllowed({allSaved,inWizard,finalStep,receiptMatches,setupReady}){
  return !!allSaved&&(inWizard?!!finalStep&&!!receiptMatches:setupReady===true);
}
