#include "DroneWiFiTelemetryV4.h"
#include <esp_random.h>

#include <cstring>
#include <cstdio>
#include <algorithm>
#include "DwtVersion.h"

bool DroneWiFiTelemetryV4::read(const char* k,void* d,size_t n){
  return prefs.getBytesLength(k)==n&&prefs.getBytes(k,d,n)==n;
}
bool DroneWiFiTelemetryV4::write(const char* k,const void* d,size_t n){
  return prefs.putBytes(k,d,n)==n;
}
bool DroneWiFiTelemetryV4::exists(const char* k){return prefs.isKey(k);}
bool DroneWiFiTelemetryV4::route(const char* path,httpd_method_t m,esp_err_t (*fn)(httpd_req_t*)){
  httpd_uri_t uri{};uri.uri=path;uri.method=m;uri.handler=fn;uri.user_ctx=this;
  return httpd_register_uri_handler(http,&uri)==ESP_OK;
}
bool DroneWiFiTelemetryV4::begin(const char* ssid,const char* pass,const char* key,
    const ZebjusPpmControl::Config& base,int pin,void (*procedure)(),uint16_t port){
  baseConfig=base;
  const bool wifi=network.start(ssid,pass);
  const bool opened=prefs.begin("dwt4f450",false);
  char editKey[33]={},verify[33]={};
  auto validKey=[](const char* s){size_t n=strnlen(s,33);return n>=16&&n<=32&&strspn(s,"0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz")==n;};
  if(opened){
    if(exists("editKey")){
      if(!read("editKey",editKey,sizeof editKey)||!validKey(editKey))editKey[0]=0;
    }else{
      if(key&&validKey(key))snprintf(editKey,sizeof editKey,"%s",key);
      else for(int i=0;i<4;i++)snprintf(editKey+8*i,9,"%08lx",(unsigned long)esp_random());
      if(!write("editKey",editKey,sizeof editKey)||!read("editKey",verify,sizeof verify)||memcmp(editKey,verify,sizeof editKey))editKey[0]=0;
    }
  }
  char deviceId[17]={};
#ifdef DWT_HOST_TEST
  snprintf(deviceId,sizeof deviceId,"000000000001");
#else
  snprintf(deviceId,sizeof deviceId,"%012llx",(unsigned long long)ESP.getEfuseMac());
#endif
  core.init(opened?this:nullptr,esp_random(),editKey,(pin>=0||pin==-2)&&procedure,deviceId);
  core.startupSnapshot(settings);
  // A consumed schedule is never automatically retried. Only a new local
  // confirmation after power-up can authorize the user's ESC routine.
  if(core.bootESC()){
    bool confirmed=false;
    if(pin==-2){
      // USB confirmation requires a new, exact line after this boot. Never run
      // on reconnect, queued bytes, timeout or a malformed command.
      while(Serial.available()) Serial.read();
      Serial.println("ESC calibration scheduled. REMOVE PROPELLERS. Type ESC CONFIRM within 30 seconds.");
      char line[24]={}; size_t used=0; bool overflow=false;
      uint32_t start=millis();
      while(uint32_t(millis()-start)<30000){
        if(Serial.available()){
          int c=Serial.read();
          if(c=='\r'||c=='\n'){
            if(!overflow&&used&&strcmp(line,"ESC CONFIRM")==0){confirmed=true;break;}
            if(!overflow&&used&&strcmp(line,"ESC CANCEL")==0)break;
            used=0;line[0]=0;overflow=false;
          }else if(c>=32&&c<=126&&!overflow&&used<sizeof(line)-1){
            line[used++]=char(c); line[used]=0;
          }else overflow=true;
        }
        delay(1);
      }
      while(Serial.available()) Serial.read();
      Serial.println(confirmed?"ESC calibration confirmed.":"ESC calibration aborted.");
    }else{
      pinMode(pin,INPUT_PULLUP);
      bool open=false; uint32_t start=millis(),held=0;
      while(uint32_t(millis()-start)<8000){
        if(digitalRead(pin)==HIGH){open=true;held=0;}
        else if(open){
          if(!held) held=millis();
          if(uint32_t(millis()-held)>=1500){confirmed=true;break;}
        }
        delay(10);
      }
    }
    if(confirmed) procedure();
    core.finishESC(confirmed);
  }

  networkLock=xSemaphoreCreateMutex();
  if(!networkLock) return false;
  udpOK=wifi&&udp.begin(port)==1;
  if(xTaskCreate(pump,"DWT-UDP",8192,this,1,nullptr)!=pdPASS) return false;
  if(!wifi) return false;
  httpd_config_t c=HTTPD_DEFAULT_CONFIG();
  c.stack_size=10240;c.task_priority=1;c.lru_purge_enable=true;
  c.recv_wait_timeout=1;c.send_wait_timeout=1;
  bool web=httpd_start(&http,&c)==ESP_OK&&route("/",HTTP_GET,page)&&
      route("/v4",HTTP_POST,post)&&route("/v4",HTTP_OPTIONS,post);
  ap=web||udpOK;
  return web&&udpOK;
}
std::string DroneWiFiTelemetryV4::dispatch(const std::string& s,bool usb){
  if(xSemaphoreTake(networkLock,pdMS_TO_TICKS(80))!=pdTRUE) return "";
  std::string out=core.request(s,millis(),esp_random(),usb);
  xSemaphoreGive(networkLock);
  return out;
}
void DroneWiFiTelemetryV4::serialPoll(){
  if(!serialReply.empty()){
    if(uint32_t(millis()-serialAt)>1000){serialReply.clear();return;}
    int room=Serial.availableForWrite();
    if(room>0){
      size_t n=std::min({size_t(room),size_t(128),serialReply.size()-serialSent});
      serialSent+=Serial.write((const uint8_t*)serialReply.data()+serialSent,n);
      if(serialSent==serialReply.size())serialReply.clear();
    }
    return;
  }
  const char* cmd=network.readLine(Serial);
  if(!cmd) return;
  if(!strncmp(cmd,"D4,",3)||!strcmp(cmd,"KEY SHOW")){
    serialReply=dispatch(!strcmp(cmd,"KEY SHOW")?"D4,1,USBKEY":cmd,true);
    if(!serialReply.empty()){serialReply+='\n';serialSent=0;serialAt=millis();}
    return;
  }
  const bool save=strcmp(cmd,"WIFI SAVE")==0;
  if(xSemaphoreTake(networkLock,pdMS_TO_TICKS(50))!=pdTRUE){
    Serial.println("ERR busy. Retry.");return;
  }
  const bool allowed=core.serialAccess(save);
  network.command(cmd,Serial,allowed);
  if(save&&allowed)core.serialDone();
  xSemaphoreGive(networkLock);
}
void DroneWiFiTelemetryV4::pump(void* ptr){
  auto& self=*static_cast<DroneWiFiTelemetryV4*>(ptr);
  for(;;){
    self.serialPoll();
    if(xSemaphoreTake(self.networkLock,0)==pdTRUE){
      self.core.tick(millis());
      xSemaphoreGive(self.networkLock);
    }
    for(int j=0;self.udpOK&&j<3;j++){
      int n=self.udp.parsePacket();
      if(n<=0) break;
      if(n>511){self.udp.clear();continue;}
      char buf[512];auto ip=self.udp.remoteIP();uint16_t port=self.udp.remotePort();
      if(self.udp.read((uint8_t*)buf,n)!=n) continue;
      auto s=self.dispatch(std::string(buf,n));
      if(!s.empty()&&self.udp.beginPacket(ip,port)){
        self.udp.write((const uint8_t*)s.data(),s.size());self.udp.endPacket();
      }
    }
    vTaskDelay(1);
  }
}
esp_err_t DroneWiFiTelemetryV4::page(httpd_req_t* req){
  static const char info[]="{\"firmware\":\"AREION_D4\",\"version\":\"" AREION_D4_VERSION "\",\"protocol\":\"D4\",\"post\":\"/v4\",\"maxStations\":1}";
  httpd_resp_set_type(req,"application/json");
  return httpd_resp_send(req,info,sizeof(info)-1);
}
esp_err_t DroneWiFiTelemetryV4::post(httpd_req_t* req){
  // Browser clients may run on a local development server. Do not reflect arbitrary origins.
  char origin[96]={};
  if(httpd_req_get_hdr_value_len(req,"Origin")){
    if(httpd_req_get_hdr_value_str(req,"Origin",origin,sizeof origin)!=ESP_OK||!dwt::webOrigin(origin))
      return httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"Unsupported origin");
    httpd_resp_set_hdr(req,"Access-Control-Allow-Origin",origin);
    httpd_resp_set_hdr(req,"Vary","Origin, Access-Control-Request-Private-Network");
  }
  if(req->method==HTTP_OPTIONS){
    if(!origin[0])return httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"Missing origin");
    httpd_resp_set_hdr(req,"Access-Control-Allow-Methods","POST, OPTIONS");
    httpd_resp_set_hdr(req,"Access-Control-Allow-Headers","X-DWT, Content-Type");
    httpd_resp_set_hdr(req,"Access-Control-Allow-Private-Network","true");
    httpd_resp_set_hdr(req,"Access-Control-Max-Age","600");
    return httpd_resp_send(req,"",0);
  }
  char header[8]={};
  if(!req->content_len||req->content_len>511||
     httpd_req_get_hdr_value_str(req,"X-DWT",header,sizeof header)!=ESP_OK||strcmp(header,"4"))
    return httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"Invalid DWT request");
  char buf[512];size_t i=0;
  while(i<req->content_len){
    int n=httpd_req_recv(req,buf+i,req->content_len-i);
    if(n<=0) return ESP_FAIL;
    i+=size_t(n);
  }
  auto* me=static_cast<DroneWiFiTelemetryV4*>(req->user_ctx);
  auto out=me->dispatch(std::string(buf,i));
  httpd_resp_set_type(req,"text/plain");
  httpd_resp_set_hdr(req,"Cache-Control","no-store");
  return httpd_resp_send(req,out.data(),out.size());
}
void DroneWiFiTelemetryV4::calibration(int status,int count,float r,float p,float y){
  live.gyro=status;live.samples=count;
  live.bias[0]=r;live.bias[1]=p;live.bias[2]=y;
  core.updateCalibration(status,count,live.bias);
}
bool DroneWiFiTelemetryV4::receiveWiFiData(ZebjusPpmControl& ppm,bool healthy){
  uint32_t old=settings.generation;
  input=core.inputs(settings);
  const bool changed=previousEpoch!=input.epoch||old!=settings.generation;
  const bool wifi=setting(dwt::SOURCE)==1;
  if(changed){
    previousEpoch=input.epoch;
    ZebjusRcState::Config c=baseConfig;
    c.flightModeChannel=wifi?0:setting(dwt::RX,0);
    c.modeLow=setting(dwt::RX,1);c.modeHigh=setting(dwt::RX,2);
    c.signalTimeoutMs=setting(dwt::RX,wifi?4:3);
    for(int i=0;i<8;i++) c.reverse[i]=setting(dwt::RX,5+i)!=0;
    c.armHoldMs=setting(dwt::ARMING,0);c.disarmHoldMs=setting(dwt::ARMING,1);
    c.autoDisarmMs=setting(dwt::ARMING,2);c.throttleLow=setting(dwt::ARMING,3);
    c.yawRight=setting(dwt::ARMING,4);c.yawLeft=setting(dwt::ARMING,5);
    c.yawNeutralBand=setting(dwt::ARMING,6);c.throttleMovement=setting(dwt::ARMING,7);
    rc.begin(c);
  }
  auto rx=ppm.diagnostics();
  const uint32_t now=millis();
  bool allow=healthy&&input.setupReady&&input.storageReady&&!input.writing&&!input.gyroRequest&&!changed&&live.gyro==dwt::CAL_OK;
  if(wifi){
    auto& f=input.frame;
    bool window=input.gateId&&uint32_t(now-input.gateTime)<uint32_t(setting(dwt::ARMING,0))+4000;
    bool wasArmed=rc.state().armed;
    rc.update(now,ap,f.valid,f.time,f.sequence,8,f.ch,allow);
    if(!wasArmed&&!window&&(rc.state().armed||rc.state().status==ZebjusRcState::Status::ArmHolding))
      rc.forceDisarm();
    if(input.gateId&&(!allow||!window||rc.state().armed||!rc.state().signalValid||
         rc.state().channels[2]>setting(dwt::ARMING,3))) {
      if(!wasArmed&&rc.state().armed&&rc.state().channels[2]>setting(dwt::ARMING,3)) rc.forceDisarm();
      core.resetGate(input.gateId);
    }
  } else {
    rc.update(now,rx.running,rx.validFrames!=0,uint32_t(rx.receivedAtUs/1000),
              rx.validFrames,rx.frame.count,rx.frame.us,allow);
  }
  return changed;
}
bool DroneWiFiTelemetryV4::angleTarget() const {
  return setting(dwt::SOURCE)==1?input.apMode==1:state().flightMode!=ZebjusRcState::FlightMode::Rate;
}
bool DroneWiFiTelemetryV4::allowOutputs(bool healthy){
  if(!healthy) {rc.forceDisarm();core.resetGate(input.gateId);}
  live.imu=healthy;live.rc=rc.state();live.applied=settings.generation;
  live.failsafe=!healthy||!input.setupReady||!input.storageReady||!live.rc.signalValid||live.gyro!=dwt::CAL_OK||input.writing;
  if(!core.publish(live,input.epoch)){rc.forceDisarm();live.rc=rc.state();return false;}
  return live.rc.armed&&healthy&&!live.failsafe;
}
void DroneWiFiTelemetryV4::sendWiFiData(float w,bool angle,const float* sensors,const int* duty,uint32_t us){
  live.weight=w;live.angle=angle;
  memcpy(live.sensors,sensors,sizeof live.sensors);memcpy(live.motors,duty,sizeof live.motors);
  live.dt=us;if(us>4200) ++live.overruns;
  live.sample=millis();core.publish(live,input.epoch);
}
