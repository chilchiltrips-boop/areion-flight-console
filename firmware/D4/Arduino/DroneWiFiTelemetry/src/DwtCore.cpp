#include "DwtCore.h"
#include "DwtVersion.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <cerrno>
#include <algorithm>
namespace dwt {
bool webOrigin(const char* origin){
  if(!origin)return false;
  const char* allowed[]={"https://chilchiltrips-boop.github.io","http://192.168.4.1","http://localhost:8080","http://127.0.0.1:8080",
                         "http://localhost:5173","http://127.0.0.1:5173"};
  for(auto match:allowed)if(!strcmp(match,origin))return true;
  return false;
}
const Spec specs[COUNT]={
#include "DwtFields.inc"
};
Settings::Settings() {
  for(int i=0;i<COUNT;++i) memcpy(groups[i].v,specs[i].init,sizeof(groups[i].v));
}
static int group(const char* s){
  for(int i=0;i<COUNT;++i) if(!strcmp(s,specs[i].name)) return i;
  return -1;
}
static bool valid(int g,const Values& x) {
  const auto& s=specs[g];
  for(int i=0;i<s.n;i++){
    float v=x.v[i];
    if(!std::isfinite(v)||v<s.lo[i]||v>s.hi[i]||(s.integral&&v!=std::floor(v))) return false;
  }
  return true;
}
struct Record { uint32_t magic,g,rev; Values data; uint32_t sum; };
static uint32_t check(const Record& r){
  const auto* p=reinterpret_cast<const unsigned char*>(&r);
  uint32_t c=2166136261u;
  for(size_t i=0;i<offsetof(Record,sum);i++) c=(c^p[i])*16777619u;
  return c;
}
static constexpr uint32_t MAGIC=0x44575434;
bool Core::writeGroup(int g,const Values& v,uint32_t rev){
  if(!store) return false;
  Record r{MAGIC,uint32_t(g),rev,v,0},out{};
  r.sum=check(r);
  return store->write(specs[g].name,&r,sizeof r)&&store->read(specs[g].name,&out,sizeof out)
      && !memcmp(&r,&out,sizeof r);
}
bool Core::saveEsc(int state){
  int32_t v=state,back=-1;
  if(!store||!store->write("escOnce",&v,sizeof v)||!store->read("escOnce",&back,sizeof back)||back!=v) return false;
  pending=state==ESC_REQUESTED;
  esc=state;
  return true;
}
void Core::init(Flash* f,uint32_t b,const char* key,bool hasPin,const char* deviceId){
  store=f; storage=f!=nullptr; boot=b?b:1; password=key; device=deviceId; escPin=hasPin;
  for(int i=0;store&&i<COUNT;i++){
    if(!store->exists(specs[i].name)) continue;
    Record r{};
    if(!store->read(specs[i].name,&r,sizeof r)||r.magic!=MAGIC||r.g!=uint32_t(i)||
       !r.rev||r.sum!=check(r)||!valid(i,r.data)){storage=false;continue;}
    cfg.groups[i]=r.data;
    cfg.rev[i]=r.rev;
  }
  if(store&&store->exists("escOnce")){
    int32_t v=0;
    if(!store->read("escOnce",&v,sizeof v)||v<0||v>ESC_REQUESTED){storage=false;esc=ESC_FAILED;}
    else { esc=v;pending=v==ESC_REQUESTED; }
  }
  uint32_t setup=0;
  in.setupReady=store&&store->exists("setupV1")&&store->read("setupV1",&setup,sizeof setup)&&setup==0x44345331;
  in.apMode=int(cfg.at(MODE));
  in.storageReady=storage;
}
bool Core::serialAccess(bool saving){
  Guard g(mux);
  if(live.rc.armed||in.gyroRequest||live.gyro==CAL_RUNNING||in.writing) return false;
  if(saving){in.writing=true;clearStream();}
  return true;
}
void Core::serialDone(){
  Guard g(mux);
  in.writing=false;
}
bool Core::bootESC(){
  if(!pending) return false;
  // Clear and verify the request before any possible endpoint command.
  if(!storage||!saveEsc(ESC_ABORTED)){esc=ESC_FAILED;storage=false;return false;}
  if(!escPin) return false;
  esc=ESC_WAIT; return true;
}
void Core::finishESC(bool ok){
  if(!saveEsc(ok?ESC_DONE:ESC_ABORTED)){storage=false;esc=ESC_FAILED;}
}
void Core::startupSnapshot(Settings& out){Guard guard(mux);out=cfg;}
void Core::clearStream(){
  in.frame=Frame{};in.gateId=0;in.gateTime=0;++in.epoch;
}
Inputs Core::inputs(Settings& copy){
  Guard guard(mux);
  if(copy.generation!=cfg.generation) copy=cfg;
  Inputs r=in;
  in.gyroRequest=false;
  return r;
}
bool Core::publish(const Live& sample,uint32_t epoch){
  Guard guard(mux);
  bool ok=epoch==in.epoch&&!in.writing&&!in.gyroRequest;
  live=sample;
  if(!ok){live.rc.armed=false;live.rc.armReady=false;}
  return ok;
}
void Core::resetGate(uint32_t id){
  Guard guard(mux);
  if(id==in.gateId) in.gateId=0;
}
void Core::updateCalibration(int state,int count,const float* bias){
  Guard guard(mux);live.gyro=state;live.samples=count;
  if(bias) memcpy(live.bias,bias,sizeof(live.bias));
}
void Core::tick(uint32_t now){
  if(token&&uint32_t(now-ownerAt)>=3000){
    token=0;nonce=0;lastSeq=lastCtrl=0;previous.clear();reply.clear();
    Guard guard(mux);
    if(cfg.at(SOURCE)==1) clearStream();
  }
}
static std::string num(uint32_t x){char b[16];snprintf(b,sizeof b,"%lu",(unsigned long)x);return b;}
static std::string real(float x){
  if(!std::isfinite(x)) return "0";
  char b[32];snprintf(b,sizeof b,"%.9g",double(x));return b;
}
static bool u32(const char* s,uint32_t& out){
  if(!*s) return false;
  uint64_t v=0;
  for(;*s;s++){
    if(*s<'0'||*s>'9') return false;
    v=v*10+unsigned(*s-'0');
    if(v>UINT32_MAX) return false;
  }
  out=uint32_t(v);return true;
}
static bool number(const char* s,float& out){
  if(!*s||strspn(s,"0123456789-+.eE")!=strlen(s)) return false;
  errno=0;char* end=nullptr;out=strtof(s,&end);
  return end!=s&&!*end&&!errno&&std::isfinite(out);
}
static std::string values(int g,const Settings& c){
  std::string s=std::string(specs[g].name)+","+num(c.rev[g]);
  for(int i=0;i<specs[g].n;i++) s+=","+real(c.at(Group(g),i));
  return s;
}
std::string Core::snapshot(){
  Live x;int src;float blend;
  {Guard g(mux);x=live;src=int(cfg.at(SOURCE));blend=cfg.at(STICK,3);}
  const auto& r=x.rc;
  std::string s="LIVE";
  auto add=[&](float value){s+=","+real(value);};
  for(auto value:r.channels) add(value);
  add(src);add(x.angle?1:2);add(x.angle);add(x.weight);add(blend);
  add(r.signalValid?src:0);add(r.armed);add(r.signalValid);
  s+=","+(r.signalValid?num(r.signalAgeMs):std::string("-1"));
  add(r.armReady);add(r.armElapsedMs);add(r.disarmElapsedMs);add(r.idleElapsedMs);
  add(int(r.reason));add(x.imu);
  for(auto value:x.sensors) add(value);
  for(auto value:x.motors) add(value);
  s+=","+num(x.dt)+","+num(x.overruns);
  add(x.gyro);add(x.samples);
  for(auto value:x.bias) add(value);
  add(esc);add(pending);add(storage);
  s+=","+num(x.applied)+","+num(x.sample);
  add(x.failsafe);
  return s;
}
// All callers hold the network mutex. A successful SAVE has passed NVS readback.
std::string Core::execute(const char* op,char** a,int n,uint32_t now,uint32_t stamp,uint32_t seq){
  if(!strcmp(op,"KEEP")&&!n) return "OK,KEPT";
  if(ownerUsb&&(!strcmp(op,"RC")||(!strcmp(op,"ACT")&&n&&(!strcmp(a[0],"ARM")||!strcmp(a[0],"MODE"))))) return "ERR,USB_CONFIG_ONLY";
  if(!strcmp(op,"ACT")&&n==1&&!strcmp(a[0],"SETUP_COMPLETE")){
    for(int i=0;i<COUNT;i++)if((i!=MODE||cfg.at(SOURCE)==1)&&!cfg.rev[i])return "ERR,SETUP_GROUPS";
    if(!storage)return "ERR,STORAGE";
    {Guard g(mux);
      if(live.rc.armed||!live.imu||live.gyro!=CAL_OK||pending||in.writing||in.gyroRequest)return "ERR,LOCKED";
      if(in.setupReady)return "OK,SETUP_READY";
      in.writing=true;clearStream();
    }
    const uint32_t marker=0x44345331;uint32_t readback=0;
    const bool saved=store->write("setupV1",&marker,sizeof marker)&&store->read("setupV1",&readback,sizeof readback)&&readback==marker;
    {Guard g(mux);in.setupReady=saved;in.writing=false;}
    return saved?"OK,SETUP_READY":"ERR,STORAGE";
  }
  if(!strcmp(op,"ACT")&&n==1&&!strcmp(a[0],"FLASH_PREP")){
    Guard g(mux);
    if(!ownerUsb||live.rc.armed||live.rc.signalValid||pending||in.gyroRequest||live.gyro!=CAL_OK||in.writing) return "ERR,LOCKED";
    in.writing=true;clearStream();return "OK,FLASH_READY";
  }
  {Guard g(mux);if(in.writing)return "ERR,LOCKED";}
  if(!strcmp(op,"RC")){
    if(n!=8) return "ERR,COUNT";
    if(cfg.at(SOURCE)!=1) return "ERR,PPM_SELECTED";
    Frame f;
    for(int i=0;i<8;i++){
      uint32_t v;
      if(!u32(a[i],v)||v<1000||v>2000) return "ERR,CHANNEL";
      f.ch[i]=uint16_t(v);
    }
    f.valid=true;f.sequence=seq;f.time=stamp;
    Guard g(mux);
    if(in.writing||in.gyroRequest||live.gyro!=CAL_OK) return "ERR,NOT_READY";
    if(in.frame.valid&&int32_t(stamp-in.frame.time)<0) return "ERR,OLD_FRAME";
    in.frame=f;
    return "OK,RC";
  }
  if(!strcmp(op,"ACT")&&n==1){
    if(!strcmp(a[0],"DISARM")){
      if(cfg.at(SOURCE)!=1) return "ERR,PPM_SELECTED";
      Guard g(mux);clearStream();return "OK,DISARM_REQUESTED";
    }
    if(!strcmp(a[0],"ARM")){
      if(cfg.at(SOURCE)!=1) return "ERR,PPM_SELECTED";
      Guard g(mux);
      const auto& rc=live.rc;
      if(!in.setupReady||!live.imu||live.gyro!=CAL_OK||in.gyroRequest||!in.frame.valid||
         uint32_t(now-in.frame.time)>=uint32_t(cfg.at(RX,4))||!rc.signalValid||rc.armed||
         !rc.armReady||rc.channels[2]>cfg.at(ARMING,3)||
         std::abs(int(rc.channels[0])-1500)>60||std::abs(int(rc.channels[1])-1500)>60||
         std::abs(int(rc.channels[3])-1500)>60) return "ERR,NOT_NEUTRAL";
      in.gateId=seq;in.gateTime=now;return "OK,ARM_WINDOW";
    }
    if(!strcmp(a[0],"GYRO")){
      Guard g(mux);
      if(in.gyroRequest||live.rc.armed||live.gyro==CAL_RUNNING||in.writing) return "ERR,LOCKED";
      clearStream();in.gyroRequest=true;return "OK,GYRO_REQUESTED";
    }
  }
  if(!strcmp(op,"ACT")&&n==2&&!strcmp(a[0],"MODE")){
    if(cfg.at(SOURCE)!=1) return "ERR,PPM_SELECTED";
    uint32_t v=0;
    if(!u32(a[1],v)||(v!=1&&v!=2)) return "ERR,MODE";
    Guard g(mux);in.apMode=int(v);return "OK,MODE";
  }
  bool escAction=!strcmp(op,"ACT")&&n==1&&(!strcmp(a[0],"ESC_SCHEDULE")||!strcmp(a[0],"ESC_CANCEL"));
  int id=-1;Values v{};uint32_t rev=0;
  if(escAction){
    if(!escPin&&!strcmp(a[0],"ESC_SCHEDULE")) return "ERR,NO_CONFIRM_PIN";
  } else {
    if(strcmp(op,"SAVE")||n<2) return "ERR,OP";
    id=group(a[0]);
    if(id<0||!u32(a[1],rev)||n!=specs[id].n+2) return "ERR,GROUP_OR_COUNT";
    if(id==MODE&&cfg.at(SOURCE)!=1) return "ERR,PPM_SELECTED";
    if(rev!=cfg.rev[id]) return "ERR,STALE_REVISION";
    for(int i=0;i<specs[id].n;i++) if(!number(a[2+i],v.v[i])) return "ERR,NUMBER";
    if(!valid(id,v)) return "ERR,RANGE";
  }
  if(!storage) return "ERR,STORAGE";
  { Guard g(mux);
    if(live.rc.armed||in.gyroRequest||live.gyro==CAL_RUNNING||in.writing) return "ERR,LOCKED";
    in.writing=true;clearStream();
  }
  bool same=!escAction&&rev&&memcmp(&cfg.groups[id],&v,sizeof v)==0;
  const bool ok=escAction?saveEsc(!strcmp(a[0],"ESC_CANCEL")?ESC_OFF:ESC_REQUESTED):
           (same||(rev<UINT32_MAX&&writeGroup(id,v,rev+1)));
  if(!ok) storage=false;
  { Guard g(mux);
    if(ok&&!escAction){
      cfg.groups[id]=v;
      cfg.rev[id]=rev+(same?0:1);
      if(id==MODE||id==SOURCE) in.apMode=int(cfg.at(MODE));
      ++cfg.generation;
    }
    in.storageReady=storage;
    in.writing=false;
  }
  if(!ok) return "ERR,SAVE_UNCERTAIN";
  if(escAction) return pending?"OK,SCHEDULED":"OK,CANCELLED";
  return "OK,SAVED,"+values(id,cfg);
}
std::string Core::request(const std::string& data,uint32_t now,uint32_t rnd,bool usb){
  tick(now);
  if(!data.size()||data.size()>511||data.find('\0')!=std::string::npos) return "";
  // Limited read-only compatibility. Old six-channel writes never enter the FC.
  if(data=="PING") return "PONG";
  if(data=="PIDGET") return "PIDVAL"+values(PID,cfg).substr(values(PID,cfg).find(',',4));
  if(data=="MODEGET") return cfg.at(MODE)==1?"MODEVAL,1000":"MODEVAL,2000";
  if(data=="ESCGET") return "ESCSTAT,"+num(pending)+","+num(pending?1:esc==ESC_DONE?2:esc==ESC_ABORTED?3:0);
  if(data=="CALGET") return "CALVAL,"+real(cfg.at(ACCEL,0))+","+real(cfg.at(ACCEL,1))+","+real(cfg.at(ACCEL,2))+",1,1,1,0,0";
  char s[512];memcpy(s,data.c_str(),data.size()+1);
  char* t[32]={s};int n=1;
  for(char* p=s;*p;p++){
    if(*p==','){if(n>=32||!p[1]||p==t[n-1])return "";*p=0;t[n++]=p+1;}
    else if(*p<'!'||*p>'~') return "";
  }
  uint32_t id=0;
  if(n<3||strcmp(t[0],"D4")||!u32(t[1],id)||!id) return "";
  std::string prefix="D4,"+num(id)+","+num(boot)+","+num(now)+",";
  const char* op=t[2];
  if(!strcmp(op,"HELLO")&&n==3) return prefix+"OK,HELLO,4,"+num(cfg.generation)+","+num(escPin);
  if(!strcmp(op,"INFO")&&n==3) return prefix+"OK,INFO,AREION_D4," AREION_D4_VERSION ","+device+","+num(in.setupReady);
  if(!strcmp(op,"USBKEY")&&n==3) return prefix+(usb&&serialAccess(false)&&!password.empty()?"OK,KEY,"+password:"ERR,ACCESS");
  if(!strcmp(op,"LIVE")&&n==3) return prefix+"OK,"+snapshot();
  if(!strcmp(op,"GET")&&n==4){
    int i=group(t[3]);return prefix+(i<0?"ERR,GROUP":"OK,GROUP,"+values(i,cfg));
  }
  if((!strcmp(op,"CLAIM")&&n==6)||(!strcmp(op,"USBCLAIM")&&n==5&&usb)){
    uint32_t b=0,c=0;
    if(!u32(t[3],b)||b!=boot||!u32(t[4],c)||!c||(!usb&&(password.empty()||password!=t[5]))|| (n==6&&(password.empty()||password!=t[5])))return prefix+"ERR,ACCESS";
    if(token&&(nonce!=c||ownerUsb!=usb)) return prefix+"ERR,BUSY";
    if(!token){token=rnd?rnd:1;ownerUsb=usb;nonce=c;ownerAt=now;lastSeq=lastCtrl=0;}
    return prefix+"OK,OWNER,"+num(token);
  }
  uint32_t k=0,seq=0,stamp=0;
  if(n<6||!u32(t[3],k)||!token||k!=token||ownerUsb!=usb||!u32(t[4],seq)||!seq||!u32(t[5],stamp))
    return prefix+"ERR,SESSION";
  const bool isRC=!strcmp(op,"RC");
  if(!isRC&&data==previous) return prefix+reply;
  uint32_t& last=isRC?lastCtrl:lastSeq;
  if(last&&int32_t(seq-last)<=0) return prefix+"ERR,STALE_SEQUENCE";
  const int32_t age=int32_t(now-stamp);
  if(age < -20||age >= (isRC?int(cfg.at(RX,4)):500)) return prefix+"ERR,STALE_TIME";
  last=seq;
  if(!strcmp(op,"RELEASE")&&n==6){
    {Guard g(mux); if(live.rc.armed&&cfg.at(SOURCE)==1) return prefix+"ERR,ARMED";
     if(cfg.at(SOURCE)==1) clearStream();}
    token=nonce=0;previous.clear();reply.clear();return prefix+"OK,RELEASED";
  }
  std::string result=execute(op,t+6,n-6,now,age<0?now:stamp,seq);
  if(!result.compare(0,3,"OK,")) ownerAt=now;
  if(!isRC){previous=data;reply=result;}
  return prefix+result;
}
}
