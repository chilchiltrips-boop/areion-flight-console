import {DroneWiFi,schema} from './transport.js';
import {SerialChannel} from './serial.js';
import {loadD4Release} from './release.js';
import {flashPort} from '../firmware-flash.js';
import {monitorOffline} from '../offline.js';
let deviceInfo=null,flashReceipt=null,practiceDevice=null;
import {groups,defaults,equal,neutral,pinNames,modeName,sourceName,escName,Capture,ppmPracticeIssue,wizardSteps,transmitterSteps,escSchedulingAllowed} from './model.js';
import {SensorCheck,poses} from '../calibration.js';
const $=s=>document.querySelector(s), sleep=ms=>new Promise(r=>setTimeout(r,ms));
const html=s=>String(s).replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
const assemblyViewer=new URL('../assembly/viewer.html',import.meta.url).href;
const stepNames=wizardSteps;
const lastStep=stepNames.length-1;
const txNames=transmitterSteps;
let fc=null,hello=null,live=null,received=0,lastAdvance=0,lastSample=null,epoch=0,connected=false,busy=false,pollTimer,keepTimer,controlTimer,controlOn=false,controlEpoch=0,rcPending=false;
let page='home',step=0,tx=0,settings={},draft={},checks={},receipt=null,selectedGroup='PID',capture=null,centerEvidence=null,rangeEvidence=null,txModes=new Set(),apNeutralSeen=false,scope=[],sensor=new SensorCheck(),sensorSample=null,controlChannels=neutral(defaults('RX'));
const fresh=()=>connected&&live&&performance.now()-received<500&&performance.now()-lastAdvance<500;
const editing=()=>fresh()&&fc?.owner&&!live.armed&&live.gyroState!==1&&!controlOn;
const fieldValue=(g,n)=>draft[g]?.[n]??settings[g]?.values[n]??defaults(g)[n];
const data=g=>draft[g]??settings[g]?.values??defaults(g);
function notify(s,error=false){$('#notice').textContent=s;$('#notice').classList.toggle('error',error);}
function requireEdit(){if(!editing())throw Error('Connect with the edit key; disarm, stop AP input, and wait for fresh telemetry / gyro completion.');}
function stopControl(){controlOn=false;controlEpoch++;clearTimeout(controlTimer);controlChannels=neutral(settings.RX?.values??defaults('RX'));rcPending=false;}
async function disconnect(message='Disconnected. AP RC stopped. PPM remains independent.'){
  const old=fc;stopControl();clearTimeout(pollTimer);clearInterval(keepTimer);epoch++;connected=false;fc=null;hello=null;deviceInfo=null;live=null;lastSample=null;lastAdvance=0;received=0;settings={};draft={};capture=null; sensor.stop();$('#link').textContent='Offline';notify(message);render();
  if(old){try{if(old.owner)await old.release();}catch{}finally{await old.close().catch(()=>{});}}
}
async function connect(){
  if(connected)throw Error('Disconnect before changing connection.');
  let x;
  try{
    const usb=$('#connection').value==='usb';
    if(usb){
      if(!navigator.serial)throw Error('USB requires Chrome or Edge with Web Serial.');
      const port=await navigator.serial.requestPort();
      const channel=new SerialChannel(port);x=new DroneWiFi(undefined,channel);await channel.open();
    }else x=new DroneWiFi();
    const e=++epoch,info=await x.hello();
    deviceInfo=await x.info().catch(err=>{if(usb||err.message!=='SESSION')throw err;return {version:'legacy D4',device:null};});
    const values={};for(const g of groups)values[g]=await x.get(g);
    if(practiceDevice&&practiceDevice!==deviceInfo.device){centerEvidence=rangeEvidence=null;txModes.clear();checks.directions=false;apNeutralSeen=false;}
    practiceDevice=deviceInfo.device;
    const key=$('#key').value;
    if(usb)await x.claimUSB();else if(key)await x.claim(key);
    if(e!==epoch){await x.close();return;}
    fc=x;hello=info;settings=values;draft=Object.fromEntries(groups.map(g=>[g,{...values[g].values}]));
    connected=true;$('#key').value='';
    $('#session').textContent='AREION D4 · '+deviceInfo.version+' · '+x.kind.toUpperCase()+' · '+(deviceInfo.device??'legacy')+(deviceInfo.setupReady===false?' · Setup required':'');
    let message=x.owner?'Connected. All seven groups read.':'Read-only. Enter Wi-Fi edit key and reconnect to edit.';
    if(flashReceipt&&deviceInfo.device===flashReceipt.device&&x.boot!==flashReceipt.boot&&deviceInfo.version===flashReceipt.version){message='Firmware version and device verified after reboot: '+deviceInfo.version;flashReceipt=null;}
    notify(message);render();poll(e);keepTimer=setInterval(async()=>{if(!fc?.owner||busy||e!==epoch)return;try{await x.keep();}catch(err){if(e===epoch){stopControl();notify('Editor session lost: '+err.message,true);fc.owner=0;render();}}},1000);
  }catch(err){await x?.close().catch(()=>{});await disconnect('Connection failed: '+err.message+'. Check USB cable / serial monitor or Wi-Fi local-network permission.');}
}
async function updateFirmware(){
  requireEdit();if(fc.kind!=='usb'||!deviceInfo?.device||live.valid||live.escPending||!live.imuHealthy||live.gyroState!==2)throw Error('Use USB with propellers removed, motor battery and transmitter disconnected; gyro ready, no pending ESC calibration.');
  const x=fc,oldInfo=deviceInfo;
  notify('Checking dedicated D4 release and image hashes…');
  const release=await loadD4Release();
  if(!confirm('Write verified AREION D4 '+release.version+' over USB? Remove propellers, disconnect motor power and turn off transmitter. Leave USB attached. Settings are retained.'))return;
  const l=await x.live();if(l.armed||l.valid||l.escPending||l.gyroState!==2)throw Error('FC is no longer safe for updating.');
  // Reclaim if large download expired the owner lease.
  await x.claimUSB();
  const result=await x.action('FLASH_PREP');if(result[0]!=='FLASH_READY')throw Error('FC did not lock outputs.');
  const port=x.channel.port;
  flashReceipt={device:oldInfo.device,boot:x.boot,version:release.version};
  await disconnect('FC locked for USB update. Do not unplug.');
  await flashPort(port,release,'update',(n,msg)=>notify(n+'% · '+msg));
  notify('USB write and readback complete. Reconnect USB to verify version and device. If needed, manually reset the FC.');
}
async function poll(e){
  if(e!==epoch||!fc)return;const x=fc;
  try{const l=await x.live();if(e!==epoch)return;received=performance.now();if(l.loopSampleMs!==lastSample){lastSample=l.loopSampleMs;lastAdvance=received;scope.push(l);if(scope.length>3000)scope.shift();
    if(capture)capture.sample(l);
    if(page==='wizard'&&step===4&&(tx===4||tx===txNames.length-1)&&l.valid&&l.activeSource===2)txModes.add(l.mode);
    if(controlOn&&l.source===1&&l.activeSource===1&&l.valid&&!l.armed&&l.ch3<=data('ARMING').throttleLow)apNeutralSeen=true;
    if(sensor.active&&l.imuHealthy&&l.gyroState===2&&!l.armed&&sensorSample!==l.loopSampleMs){sensorSample=l.loopSampleMs;sensor.sample([l.rateRoll,l.ratePitch,l.rateYaw,l.accX,l.accY,l.accZ],received);}
  }live=l;updateLive();
  }catch(err){if(e!==epoch)return;stopControl();notify('Telemetry interruption: '+err.message,true);if(err.message==='FC_REBOOTED'){disconnect('FC reboot detected. Reconnect for fresh settings and verification.');return;}updateLive();}
  if(e===epoch)pollTimer=setTimeout(()=>poll(e),100);
}
async function applied(generation){
  const deadline=performance.now()+2500;
  while(performance.now()<deadline){const l=await fc.live();if(l.appliedRevision===generation&&l.storageOK&&!l.armed)return l;await sleep(80);}
  throw Error('Saved response received, but loop application not verified. Reload before proceeding.');
}
async function saveGroup(g){
  requireEdit();const prev=settings[g];if(!prev)throw Error('Read group first');
  const intended={...draft[g]};const result=await fc.save({group:g,revision:prev.revision,values:intended});
  const h=await fc.hello();await applied(h.generation);settings[g]=result;draft[g]={...result.values};hello=h;
  if(g==='SOURCE'&&prev.values.inputSource!==result.values.inputSource){
    centerEvidence=rangeEvidence=null;txModes.clear();checks.directions=false;
  }
  if(g==='RX'){
    if(schema.groups.RX.some(f=>f.name.startsWith('reverse')&&prev.values[f.name]!==result.values[f.name]))checks.directions=false;
    if(['flightModeChannel','modeLow','modeHigh','reverse5','reverse6','reverse7','reverse8'].some(n=>prev.values[n]!==result.values[n]))txModes.clear();
  }
  if(['RX','SOURCE','ARMING'].includes(g))apNeutralSeen=false;
  notify(g+' saved, read back and applied (revision '+result.revision+').');return result;
}
async function saveChanged(gs){
  for(const g of gs){if(g==='MODE'&&data('SOURCE').inputSource!==1)continue;if(settings[g].revision===0||!equal(g,draft[g],settings[g].values))await saveGroup(g);}
}
async function refreshGroups(){for(const g of groups){settings[g]=await fc.get(g);draft[g]={...settings[g].values};}hello=await fc.hello();}
function btn(id,label,cls=''){return '<button data-action="'+id+'" class="'+cls+'">'+label+'</button>';}
function check(id,label){return '<label><input type="checkbox" data-check="'+id+'" '+(checks[id]?'checked':'')+'> '+label+'</label>';}
function editor(g,fields=schema.groups[g]){
  return '<div class="fields">'+fields.map(f=>{let v=fieldValue(g,f.name);const choices=f.name==='inputSource'?[[2,'PPM transmitter'],[1,'Wi-Fi AP']]:f.name==='apFlightMode'?[[1,'Angle cascade'],[2,'Rate']]:f.name.startsWith('reverse')?[[0,'Normal'],[1,'Reverse']]:null;
  return '<label>'+html(f.name)+(choices?'<select data-group="'+g+'" data-field="'+f.name+'">'+choices.map(([n,l])=>'<option value="'+n+'" '+(n===v?'selected':'')+'>'+l+'</option>').join('')+'</select>':'<input type="number" min="'+f.min+'" max="'+f.max+'" step="'+(f.integer?'1':'any')+'" value="'+(Number.isFinite(v)?v:'')+'" data-group="'+g+'" data-field="'+f.name+'">')+'</label>';}).join('')+'</div>';
}
function block(title,body){return '<section class="panel"><h2>'+title+'</h2>'+body+'</section>';}
function metric(label,k){return '<div class="metric"><span>'+label+'</span><strong data-live="'+k+'">—</strong></div>';}
function bars(motor=false){return Array.from({length:motor?4:8},(_,i)=>'<div class="barrow"><span>'+(motor?'Motor '+(i+1):'CH'+(i+1)+' '+pinNames[i])+'</span><div class="bar"><i data-bar="'+(motor?'m':'ch')+(i+1)+'"></i></div><span data-live="'+(motor?'m':'ch')+(i+1)+'">—</span></div>').join('');}
function metrics(){return '<div class="metrics">'+[['Input source','source'],['Active input','activeSource'],['Flight mode','mode'],['Armed','armed'],['Signal','valid'],['Failsafe','failsafe'],['IMU','imuHealthy'],['Loop (µs)','dtUs'],['Overruns','overruns'],['Storage','storageOK'],['Angle weight','angleWeight'],['RC age (ms)','ageMs']].map(([a,b])=>metric(a,b)).join('')+'</div>';}
function imu(){return '<div class="metrics">'+[['Roll °','kalmanRoll'],['Pitch °','kalmanPitch'],['Gyro samples','gyroSamples'],['Gyro state','gyroState'],['Roll rate','rateRoll'],['Pitch rate','ratePitch'],['Yaw rate','rateYaw'],['Acc X (g)','accX'],['Acc Y (g)','accY'],['Acc Z (g)','accZ'],['Bias roll','biasRoll'],['Bias pitch','biasPitch'],['Bias yaw','biasYaw']].map(([a,b])=>metric(a,b)).join('')+'</div>';}
function savedFlightSettings(){return groups.every(g=>(g==='MODE'&&data('SOURCE').inputSource!==1)||!!settings[g]?.revision&&equal(g,data(g),settings[g].values));}
function savedReceipt(){return !!receipt&&(!receipt.device||receipt.device===deviceInfo?.device)&&groups.every(g=>settings[g]&&settings[g].revision===receipt.groups[g]?.revision&&equal(g,data(g),receipt.groups[g].values)&&equal(g,settings[g].values,receipt.groups[g].values));}
function canScheduleEsc(){return escSchedulingAllowed({allSaved:savedFlightSettings(),inWizard:page==='wizard',finalStep:step===lastStep,receiptMatches:savedReceipt(),setupReady:deviceInfo?.setupReady});}
function esc(){return '<p class="callout">Remove propellers. Do not schedule with motors armed. On a supported build, schedule once, restart, and confirm locally; an ordinary boot never runs calibration.</p><div class="metrics">'+metric('ESC state','escState')+metric('Pending restart','escPending')+'</div><p>'+ (hello?.escPin?'Boot-confirmation capability available. On the default D4 build, use USB Serial Monitor at 115200 to type ESC CONFIRM during the 30-second boot window.':'Current firmware has no enabled boot confirmation. Install D4 v1.0.0 for the USB-confirm option.')+'</p><p id="esc-save-note"></p><div class="actions">'+btn('escSchedule','Schedule next startup','danger')+btn('escCancel','Cancel request')+'</div>'+bars(true);}
function inputPanel(){return block('Eight corrected RC channels (µs)',bars()+ '<p>Raw transmitter values are not exposed by D4. Adjust trim and endpoints on the radio; these bars show flight-controller values.</p>');}
function apPanel(){return block('Wi-Fi AP input · bench controls','<p class="callout">Experimental HTTP control. Test with propellers removed and motor power disconnected. No background streaming, no automatic arm. PPM is never overridden.</p><div class="actions">'+btn('apStart','Enable neutral stream')+btn('apStop','Stop AP stream','danger')+btn('armWindow','Request arm window','danger')+btn('apDisarm','Disarm AP','danger')+btn('mode1','Angle')+btn('mode2','Rate')+'</div><div class="fields">'+pinNames.map((n,i)=>'<label>'+n+' <output id="raw'+i+'">'+controlChannels[i]+'</output><input type="range" data-rc="'+i+'" min="1000" max="2000" step="1" value="'+controlChannels[i]+'" '+(!controlOn?'disabled':'')+'></label>').join('')+'</div><p id="ap-note">Stream stopped.</p><p>Arm acceptance is shown only by live FC status. After an arm-window request, use the normal corrected yaw gesture. Stop sends no more RC; firmware applies its timeout.</p>');}
function transmitter(){
  const inner=[
    ['Receiver link','Power the receiver correctly; select PPM output on the transmitter. Check all eight channels. '+inputPanel()],
    ['Stick center · practice','Center roll, pitch and yaw; throttle fully low. Capture for about 2 seconds. This is a browser-only learning exercise; no center values are saved to the FC. '+btn('center','Capture centers')+'<p id="capture-note"></p>'+inputPanel()],
    ['Stick endpoints · practice','Move all four axes through their full ranges, then return throttle low and yaw centered. The browser shows measured ranges for practice only; no endpoint values are saved to the FC. '+btn('range','Start capture')+' '+btn('finishRange','Finish capture')+'<p id="capture-note"></p>'+inputPanel()],
    ['Channel direction','Set reversals only if the corrected values move in the wrong direction. These receiver settings are saved; practice captures are not reset. '+editor('RX',schema.groups.RX.filter(f=>f.name.startsWith('reverse')))+btn('saveRX','Save reversal group','primary')+inputPanel()+check('directions','I verified corrected Roll/Pitch/Throttle/Yaw directions on the radio.')],
    ['Mode switch','Low selects Angle; high selects Rate. Mid-band retains previous mode. Save and move the selected switch both ways. '+editor('RX',schema.groups.RX.slice(0,3))+btn('saveRX','Save RX group','primary')+'<p id="mode-evidence"></p>'+metric('Actual mode','mode')],
    ['Arming & timeouts','Settings use the original yaw-right/yaw-left arming logic. No arm is sent by the wizard. '+editor('ARMING')+editor('RX',schema.groups.RX.slice(3,5))+btn('saveArming','Save arming and RX','primary')],
    ['Verify input','Review the two browser-only practice captures and confirm corrected directions and both flight modes. Center and endpoint results are not written to the FC. '+btn('center','Capture centers')+' '+btn('range','Start endpoints')+' '+btn('finishRange','Finish endpoints')+'<p id="capture-note"></p><p id="mode-evidence"></p>'+check('directions','I verified corrected Roll/Pitch/Throttle/Yaw directions on the radio.')+inputPanel()]
  ];
  if(data('SOURCE').inputSource===1)return block('AP neutral and timeout check','<p>Settings apply to the selected input. Start a neutral-only stream to validate eight channels, then stop it and confirm FC timeout. No arm or movement is sent.</p>'+editor('RX',schema.groups.RX.slice(3))+editor('ARMING')+btn('saveArming','Save RX & arming','primary')+'<div class="actions">'+btn('apNeutral','Start neutral test')+btn('apStop','Stop and test timeout')+'</div><p id="ap-note"></p>'+inputPanel()+check('apReviewed','Verified neutral channels and timeout after stream stopped.'));
  return '<p class="muted">Transmitter setup '+(tx+1)+' / '+txNames.length+'</p>'+block(inner[tx][0],inner[tx][1])+'<div class="actions">'+(tx>0?btn('txBack','Previous transmitter step'):'')+(tx<txNames.length-1?btn('txNext','Next transmitter step','primary'):'')+'</div>';
}
function wizard(){
  const content=[
    block('Before setup','<p>Connect over USB, or connect to the FC AP with its private edit key. Remove propellers, disconnect ESC motor power and power the FC safely for setup. Use the existing PPM radio independently.</p><div class="checks">'+check('safe','Propellers removed and motor battery / motor power disconnected.')+check('stationary','Frame secure on a stable bench.')+'</div>'+metrics()),
    block('Fixed hardware','<p>XIAO ESP32-C6 · MPU6050 · quad X · PWM 250 Hz / 12 bit.</p><div class="table-wrap"><table><tr><th>Function</th><th>Pin</th></tr><tr><td>Motors 1–4</td><td>D0, D1, D2, D3</td></tr><tr><td>MPU6050 I²C</td><td>D4 SDA / D5 SCL</td></tr><tr><td>PPM</td><td>D10</td></tr></table></div>'+check('hardware','Wiring, motor order and orientation verified, no powered motors.')),
    block('Gyroscope · FC calibration',imu()+'<p>2000 stationary samples on FC; calculated at startup and on calibration request. No bias is invented or stored in the browser.</p>'+btn('gyro','Recalibrate gyro'))+block('Accelerometer additive offsets (g)',editor('ACCEL')+'<div class="actions">'+btn('level','Capture level')+btn('six','Six-face capture')+btn('sensorStop','Stop capture')+btn('applyAcc','Use measured offsets')+btn('saveACCEL','Save offsets','primary')+'</div><p id="sensor-note"></p>'+check('levelVerified','Level orientation / offset result checked.')),
    block('Control source',editor('SOURCE')+'<p>PPM is default. Save the selected source to FC NVS; AP remains available for telemetry. No automatic fallback or arm.</p>'+btn('saveSOURCE','Save source','primary')),
    transmitter(),
    block('Mode & response',data('SOURCE').inputSource===1?editor('MODE')+editor('STICK'): '<p>PPM mode follows the configured AUX switch.</p>'+editor('STICK'))+block('Original F450 PID defaults','<p>Rate (inner loop) and Angle (outer cascade) share the fixed flight loop. Restore the supplied default preset only when intentionally requested.</p>'+'<h3>Rate PID · roll / pitch / yaw</h3>'+editor('PID',schema.groups.PID.slice(0,9))+'<h3>Angle PID · roll / pitch</h3>'+editor('PID',schema.groups.PID.slice(9))+'<div class="actions">'+btn('defaultPID','Restore original PID preset')+btn('saveFlight','Save modes, stick and PID','primary')+'</div>'),
    block('Review configuration','<p>Review every group, save changed groups one by one, then read back every value and the applied generation. Existing tuned gains are not silently replaced.</p>'+groups.map(g=>'<details><summary>'+g+' · '+(settings[g]&&equal(g,data(g),settings[g].values)?'matches FC':'edited')+'</summary>'+html(JSON.stringify(data(g)))+'</details>').join('')+'<div class="actions">'+btn('reviewSave','Save and verify all groups','primary')+'</div>'+check('review','I reviewed all settings; no arm command has been requested.')),
    block('ESC calibration · final step','<p>All required flight settings must already be saved and read back. Choose one-shot ESC calibration or deliberately skip it if the ESCs are already calibrated.</p>'+esc()+check('escChecked','ESC calibration is complete or I deliberately choose to skip it.'))+
    block('Restart & verify saved settings','<p>Power cycle the same FC after saving (and, if scheduled, complete the locally confirmed ESC calibration). Reconnect using USB or Wi-Fi, let gyro calibration finish, and verify settings readback. This is the final verification before Finish setup.</p>'+check('sameBoard','I restarted and reconnected to the same physical controller.')+btn('verifyRestart','Verify restarted FC','primary')+'<p id="receipt-note">'+(receipt?.verified?'Verified after restart.':'Awaiting verified restart.')+'</p>')
  ];
  return '<h1>Vehicle setup wizard</h1><div class="layout"><aside class="panel steps">'+stepNames.map((s,i)=>'<button data-step="'+i+'" class="'+(i===step?'active':'')+'" '+(i>step?'disabled':'')+'>'+String(i+1).padStart(2,'0')+' · '+s+'</button>').join('')+'</aside><div>'+content[step]+'<div class="actions">'+btn('back','Back')+(step<lastStep?(step===4&&data('SOURCE').inputSource!==1&&tx<txNames.length-1?'':btn('next','Continue','primary')):btn('finish','Finish setup','primary'))+'</div></div></div>';
}
function render(){
  for(const b of document.querySelectorAll('nav button'))b.setAttribute('aria-current',String(b.dataset.page===page));
  $('#page').innerHTML=page==='wizard'?wizard():page==='live'?'<h1>Flight data</h1>'+block('Controller status',metrics())+'<div class="grid">'+inputPanel()+block('Motor PWM duty counts',bars(true))+block('IMU and attitude',imu())+'</div>'+apPanel()+block('Telemetry log',btn('export','Export CSV')):page==='settings'?'<h1>Flight settings</h1>'+block('Configuration groups','<div class="actions">'+groups.map(g=>'<button data-selectgroup="'+g+'">'+g+'</button>').join('')+'</div>'+editor(selectedGroup)+'<div class="actions">'+btn('defaultGroup','Load defaults locally')+btn('saveSelected','Save group','primary')+btn('reload','Reload FC groups')+'</div>')+block('ESC / motors',esc()):page==='assembly'?'<h1>Assembly</h1><iframe title="AREION assembly viewer" src="'+html(assemblyViewer)+'"></iframe>':'<h1>AREION Flight Console</h1><div class="grid">'+[['wizard','Vehicle setup wizard','Input, IMU, PID, ESC and save verification'],['live','Flight data','RC, IMU, motors, mode and live telemetry'],['settings','Flight settings','Edit all seven D4 setting groups'],['assembly','Assembly','Existing AREION assembly guide']].map(([p,t,d])=>'<button class="tile" data-page="'+p+'"><strong>'+t+'</strong><span>'+d+'</span></button>').join('')+'</div>'+block('Flight controller',metrics())+'<p>D4 edition for the existing F450 firmware. Legacy A1 remains available from the navigation.</p>';
  updateLive();
}
function updateLive(){
  const ok=fresh();
  $('#usbKey').disabled=busy||!editing()||fc?.kind!=='usb';
  $('#flash').disabled=busy||!editing()||fc?.kind!=='usb'||!deviceInfo?.device;
  $('#connect').disabled=busy||connected;$('#disconnect').disabled=busy||!connected;
  $('#link').textContent=connected?(ok?(fc?.owner?'D4 · Editor':'D4 · Read only'):'D4 · Waiting'):'Offline';
  $('#sample').textContent=ok?'Live · '+scope.length+' samples':'No fresh telemetry';
  for(const el of document.querySelectorAll('[data-live]')){
    const k=el.dataset.live,v=ok?live[k]:null;
    el.textContent=v===null||v===undefined?'—':k==='source'||k==='activeSource'?sourceName(v):k==='mode'?modeName(v):k==='escState'?escName(v):k==='gyroState'?['Idle','Running','OK','Failed'][v]:['armed','valid','failsafe','imuHealthy','storageOK','escPending'].includes(k)?(v?'YES':'NO'):Number.isInteger(v)?v:v.toFixed(3);
    if(k==='armed'&&v)el.classList.add('warn');else el.classList.remove('warn');
  }
  for(const el of document.querySelectorAll('[data-bar]')){const k=el.dataset.bar;el.style.width=ok?Math.max(0,Math.min(100,(live[k]-1000)/(k[0]==='m'?1048:1000)*100))+'%':'0%';}
  if($('#capture-note'))$('#capture-note').textContent=capture?'Capturing '+capture.count+' samples · '+capture.min.slice(0,4).map((v,i)=>Number.isFinite(v)?v+'–'+capture.max[i]:'—').join(' | '):
    'Centers: '+(centerEvidence?'practice completed ('+(centerEvidence.center(data('ARMING'))?'within target':'review trim / throttle')+')':'practice pending')+
    ' · Endpoints: '+(rangeEvidence?'practice completed ('+(rangeEvidence.endpoints()?'within target':'review transmitter range')+')':'practice pending')+' · FC calibration values not saved.';
  if($('#mode-evidence'))$('#mode-evidence').textContent='Observed: '+([...txModes].map(modeName).join(', ')||'none');
  if($('#sensor-note'))$('#sensor-note').textContent=sensor.note+' '+(sensor.ready?'Measured offsets: '+sensor.offsets.map(v=>v.toFixed(4)).join(', '):sensor.active?'Progress '+Math.round(sensor.progress*100)+'% · faces '+sensor.faces.size:'');
  if($('#ap-note'))$('#ap-note').textContent=(controlOn?'Streaming AP frames':'AP stream stopped')+' · neutral observed: '+(apNeutralSeen?'yes':'no')+' · '+(ok&&live.failsafe?'failsafe ON':'');
  if($('#esc-save-note'))$('#esc-save-note').textContent=canScheduleEsc()?'Settings saved. ESC scheduling is available.':'Save and verify all flight settings in the wizard before scheduling ESC calibration.';
  for(const el of document.querySelectorAll('[data-action]')){
    const a=el.dataset.action;
    if(['saveRX','saveArming','saveACCEL','saveSOURCE','saveFlight','reviewSave','saveSelected','gyro','escSchedule','escCancel','level','six','applyAcc','apStart','apNeutral','verifyRestart'].includes(a))el.disabled=busy||!editing()||(a==='escSchedule'&&(!hello?.escPin||!canScheduleEsc()))||(['apStart','apNeutral'].includes(a)&&fc?.kind==='usb');
    else if(['armWindow','apDisarm','mode1','mode2'].includes(a))el.disabled=busy||!controlOn||!ok||live.source!==1||!fc?.owner;
    else el.disabled=busy;
  }
}
function requireSafe(){if(!checks.safe&&!window.confirm('Confirm propellers removed and motor power disconnected for bench testing.'))throw Error('Bench confirmation required.');}
function startControl(onlyNeutral=false){
  requireEdit();requireSafe();if(fc.kind==='usb')throw Error('Switch connection to Wi-Fi AP for the neutral RC test.');if(live.source!==1||data('SOURCE').inputSource!==1)throw Error('Save Wi-Fi AP source first.');
  stopControl();controlChannels=neutral(settings.RX.values);controlOn=true;apNeutralSeen=false;const ce=controlEpoch,x=fc;
  async function send(){if(ce!==controlEpoch||!controlOn||!connected||document.hidden||!fresh()){stopControl();render();return;}
    const t=performance.now();try{await x.control(onlyNeutral?neutral(settings.RX.values):controlChannels.slice());}
    catch(err){if(ce===controlEpoch){stopControl();notify('AP control stopped: '+err.message,true);render();}return;}
    if(ce===controlEpoch)controlTimer=setTimeout(send,Math.max(0,20-(performance.now()-t)));
  }send();render();
}
function captureCenter(){capture=new Capture();const c=capture,e=epoch;setTimeout(()=>{if(e!==epoch||capture!==c)return;centerEvidence=c.practiced()?c:null;capture=null;notify(centerEvidence?'Center practice completed. '+(c.center(data('ARMING'))?'Within target. ':'Review trim / throttle if needed. ')+'Nothing saved to FC.':'No valid PPM samples. Repeat center practice.',!centerEvidence);updateLive();},2200);}
function validateTx(){if(!settings.RX?.revision||!settings.ARMING?.revision||!equal('RX',data('RX'),settings.RX.values)||!equal('ARMING',data('ARMING'),settings.ARMING.values))throw Error('Save RX and arming groups before verifying input.');if(data('SOURCE').inputSource===1){if(controlOn||!apNeutralSeen||!fresh()||!live.failsafe||live.valid||!checks.apReviewed)throw Error('Complete neutral AP stream and timeout check.');return;}
  const issue=ppmPracticeIssue({fresh:fresh(),live,centerDone:!!centerEvidence,endpointsDone:!!rangeEvidence,directions:checks.directions,modes:txModes});if(issue)throw Error(issue);}
function advance(){if(sensor.active||capture||controlOn)throw Error('Finish or stop active capture and input streaming first.');if(!fresh()||live.armed)throw Error('Fresh disarmed FC required.');
  if(step===0&&(!checks.safe||!checks.stationary||!fc.owner))throw Error('Confirm safety and connect as editor.');
  if(step===1&&!checks.hardware)throw Error('Confirm hardware.');
  if(step===2&&(!live.imuHealthy||live.gyroState!==2||live.gyroSamples!==2000||!checks.levelVerified||!settings.ACCEL?.revision||!equal('ACCEL',data('ACCEL'),settings.ACCEL.values)))throw Error('Complete gyro and verify/save offsets.');
  if(step===3&&(!settings.SOURCE?.revision||!equal('SOURCE',data('SOURCE'),settings.SOURCE.values)))throw Error('Save source.');
  if(step===4)validateTx();
  if(step===5&&['PID','STICK',...(data('SOURCE').inputSource===1?['MODE']:[])].some(g=>!settings[g]?.revision||!equal(g,data(g),settings[g].values)))throw Error('Save flight settings.');
  if(step===6&&(!savedReceipt()||!checks.review))throw Error('Save, read back and confirm all settings before ESC calibration.');
  step++;render();
}
async function action(a){
  if(a==='next'){advance();return;}if(a==='back'){step=Math.max(0,step-1);render();return;}
  if(a==='txBack'){capture=null;tx=Math.max(0,tx-1);render();return;}
  if(a==='txNext'){capture=null;tx=Math.min(txNames.length-1,tx+1);render();return;}
  if(a==='center'){if(!fresh()||live.activeSource!==2||live.armed)throw Error('Valid disarmed PPM required.');captureCenter();return;}
  if(a==='range'){if(!fresh()||live.activeSource!==2||live.armed)throw Error('Valid disarmed PPM required.');capture=new Capture();rangeEvidence=null;return;}
  if(a==='finishRange'){rangeEvidence=capture?.practiced()?capture:null;capture=null;notify(rangeEvidence?'Endpoint practice completed. '+(rangeEvidence.endpoints()?'Within target. ':'Review transmitter range if needed. ')+'Nothing saved to FC.':'No valid PPM samples. Start endpoint practice and move the sticks.',!rangeEvidence);return;}
  if(a==='apStart'||a==='apNeutral'){startControl(a==='apNeutral');return;}
  if(a==='apStop'){stopControl();render();return;}
  if(a==='armWindow'){if(deviceInfo?.setupReady===false)throw Error('Finish setup first.');requireSafe();if(!fresh()||!controlOn||live.armed)throw Error('Fresh neutral AP required');await fc.action('ARM');notify('Arm window accepted; FC remains disarmed until the normal yaw gesture succeeds.');return;}
  if(a==='apDisarm'){try{await fc.action('DISARM');}finally{stopControl();render();}notify('AP disarm requested; verify LIVE Armed = NO.');return;}
  if(a==='mode1'||a==='mode2'){await fc.action('MODE',+a.slice(-1));return;}
  if(a==='gyro'){requireEdit();requireSafe();await fc.action('GYRO');notify('Gyro calibration requested; keep frame stationary.');return;}
  if(a==='level'||a==='six'){requireEdit();requireSafe();sensor.stop();sensor.start(performance.now(),schema.groups.ACCEL.map(f=>settings.ACCEL.values[f.name]),a==='level'?'level':'six');return;}
  if(a==='sensorStop'){sensor.stop();updateLive();return;}
  if(a==='applyAcc'){requireEdit();if(!sensor.ready)throw Error('Complete a valid calibration first');draft.ACCEL=Object.fromEntries(schema.groups.ACCEL.map((f,i)=>[f.name,sensor.offsets[i]]));render();return;}
  if(a==='defaultPID'||a==='defaultGroup'){let g=a==='defaultPID'?'PID':selectedGroup;draft[g]=defaults(g);render();notify(g+' defaults staged locally; Save to apply.');return;}
  if(a==='reload'){requireEdit();await refreshGroups();render();return;}
  if(a==='saveFlight'){await saveChanged(['MODE','STICK','PID']);render();return;}
  if(a==='saveArming'){await saveChanged(['RX','ARMING']);render();return;}
  if(a==='saveSelected'){await saveGroup(selectedGroup);render();return;}
  if(['saveRX','saveACCEL','saveSOURCE'].includes(a)){await saveGroup(a.slice(4));render();return;}
  if(a==='escSchedule'){requireEdit();if(!canScheduleEsc())throw Error('Save and verify all flight settings before ESC calibration.');if(!hello?.escPin)throw Error('Boot confirmation unavailable');if(!confirm('ESC calibration can drive all motors at high output. Remove all propellers. Schedule a one-shot request for the next boot?'))return;await fc.action('ESC_SCHEDULE');const l=await fc.live();if(!l.escPending)throw Error('ESC schedule not verified.');if(receipt){receipt.boot=fc.boot;receipt.verified=false;checks.sameBoard=false;checks.escChecked=false;}render();notify('ESC schedule verified. Next boot requires local confirmation; no automatic retry.');return;}
  if(a==='escCancel'){requireEdit();await fc.action('ESC_CANCEL');if((await fc.live()).escPending)throw Error('Cancellation not verified');notify('ESC schedule cancelled.');return;}
  if(a==='reviewSave'){requireEdit();if(['SOURCE','RX','ARMING','ACCEL'].some(g=>!equal(g,data(g),settings[g].values)))throw Error('Return to the input or IMU steps to save and re-verify changed settings.');await saveChanged(groups);const expected=Object.fromEntries(groups.map(g=>[g,{...settings[g],values:{...settings[g].values}}]));await refreshGroups();if(groups.some(g=>settings[g].revision!==expected[g].revision||!equal(g,settings[g].values,expected[g].values)))throw Error('Readback mismatch');await applied(hello.generation);receipt={boot:fc.boot,device:deviceInfo?.device,groups:expected,verified:false};notify('All groups verified. Restart the same FC.');render();return;}
  if(a==='verifyRestart'){requireEdit();if(!receipt||!checks.sameBoard||fc.boot===receipt.boot||(receipt.device&&deviceInfo?.device!==receipt.device))throw Error('Restart the same FC and reconnect first.');await refreshGroups();if(groups.some(g=>settings[g].revision!==receipt.groups[g].revision||!equal(g,settings[g].values,receipt.groups[g].values)))throw Error('Restart readback mismatch.');const l=await applied(hello.generation);if(l.gyroState!==2||l.gyroSamples!==2000||!l.imuHealthy||l.escPending)throw Error('Wait for gyro or resolve pending ESC calibration.');receipt.verified=true;notify('Restart verified: all settings persisted and gyro is ready.');render();return;}
  if(a==='finish'){if(step!==lastStep||!checks.escChecked||!receipt?.verified||!savedReceipt()||!fresh()||live.escPending||live.armed||!live.imuHealthy||!live.storageOK)throw Error('Complete or skip ESC calibration and verify the restarted FC before finishing.');if(deviceInfo?.device){requireEdit();const r=await fc.action('SETUP_COMPLETE');if(r[0]!=='SETUP_READY'||!(await fc.info()).setupReady)throw Error('Setup unlock readback failed.');deviceInfo.setupReady=true;$('#session').textContent=$('#session').textContent.replace(' · Setup required','');}page='live';render();notify('Setup complete. FC remains disarmed. PPM uses normal transmitter gestures; verify receiver failsafe separately before flight. AP requires an explicit arm window and yaw gesture.');return;}
  if(a==='export'){const text=[schema.live.join(','),...scope.map(l=>schema.live.map(k=>l[k]).join(','))].join('\n');const url=URL.createObjectURL(new Blob([text],{type:'text/csv'}));const a=document.createElement('a');a.href=url;a.download='areion-d4-telemetry.csv';a.click();setTimeout(()=>URL.revokeObjectURL(url),1000);return;}
}
document.addEventListener('input',e=>{const t=e.target;if(t.dataset.group){draft[t.dataset.group]??={...defaults(t.dataset.group)};draft[t.dataset.group][t.dataset.field]=t.value===''?NaN:Number(t.value);if(receipt)receipt.verified=false;}
  if(t.dataset.check)checks[t.dataset.check]=t.checked;
  if(t.dataset.rc!==undefined&&controlOn&&page==='live'){controlChannels[+t.dataset.rc]=+t.value;$('#raw'+t.dataset.rc).textContent=t.value;}
});
document.addEventListener('click',async e=>{const b=e.target.closest('button');if(!b||b.disabled||busy)return;if(['connect','disconnect','usbKey','flash'].includes(b.id)){
    busy=true;updateLive();try{
      if(b.id==='connect')await connect();
      else if(b.id==='disconnect')await disconnect();
      else if(b.id==='usbKey'){requireEdit();const secret=await fc.usbKey();prompt('Copy your private Wi-Fi edit key. Do not publish it.',secret);}
      else await updateFirmware();
    }catch(err){notify(err.message,true);}finally{busy=false;updateLive();}return;}

  if(b.dataset.page){stopControl();sensor.stop();capture=null;page=b.dataset.page;render();return;}
  if(b.dataset.step!==undefined){step=+b.dataset.step;render();return;}
  if(b.dataset.selectgroup){selectedGroup=b.dataset.selectgroup;render();return;}
  if(b.dataset.action){busy=true;updateLive();try{await action(b.dataset.action);}catch(err){notify(err.message,true);}finally{busy=false;updateLive();}}
});
document.addEventListener('visibilitychange',()=>{if(document.hidden){stopControl();sensor.stop();}else{render();}});
window.addEventListener('pagehide',stopControl);
window.addEventListener('blur',()=>{if(controlOn){stopControl();render();}});
render();

monitorOffline({workers:navigator.serviceWorker,core:document.querySelector('meta[name=areion-core]')?.content,update:({detail})=>{$('#offline-note').textContent=detail;}});
