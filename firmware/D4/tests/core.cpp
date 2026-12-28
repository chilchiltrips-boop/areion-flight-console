#include "DwtCore.h"
#include <cassert>
#include <map>
#include <cstring>
#include <iostream>
using namespace dwt;
class Memory:public Flash{
public:
  std::map<std::string,std::string> blobs;
  int writes=0;
  bool fail=false;
  bool exists(const char*k) override{return blobs.count(k);}
  bool read(const char*k,void*d,size_t n)override{
    if(!exists(k)||blobs[k].size()!=n) return false;
    memcpy(d,blobs[k].data(),n);return true;
  }
  bool write(const char*k,const void*d,size_t n)override{
    if(fail)return false;
    ++writes;blobs[k]=std::string((const char*)d,n);return true;
  }
};
int main(){
  assert(webOrigin("http://localhost:5173")&&webOrigin("http://127.0.0.1:8080"));
  assert(!webOrigin("null")&&!webOrigin("http://localhost:8080.example.org")&&!webOrigin("http://192.168.4.2"));
  Memory flash;
  Core c;
  c.init(&flash,123,"test",true);
  c.updateCalibration(CAL_OK,2000,nullptr);
  auto expect=[&](std::string req,std::string text,uint32_t at=1000){
    auto s=c.request(req,at,42);
    if(s.find(text)==std::string::npos){std::cerr<<req<<" -> "<<s<<" expected "<<text<<std::endl;abort();}
  };
  expect("D4,1,GET,SOURCE","GROUP,SOURCE,0,2");
  expect("D4,2,CLAIM,123,8,bad","ERR,ACCESS");
  expect("D4,3,CLAIM,123,8,test","OK,OWNER,42");
  expect("D4,4,CLAIM,123,9,test","ERR,BUSY");
  expect("D4,5,RC,42,1,1000,1500,1500,1000,1500,1500,1500,1500,1500","ERR,PPM_SELECTED");
  expect("D4,6,SAVE,42,1,1000,PID,0,1","ERR,GROUP_OR_COUNT");
  expect("D4,7,SAVE,42,2,1000,SOURCE,0,1","SAVED,SOURCE,1,1");
  expect("D4,7,SAVE,42,2,1000,SOURCE,0,1","SAVED,SOURCE,1,1");
  assert(flash.writes==1);
  expect("D4,9,SAVE,42,3,1000,SOURCE,0,2","ERR,STALE_REVISION");
  expect("D4,10,SAVE,42,4,1000,SOURCE,1,1","SAVED,SOURCE,1,1");
  assert(flash.writes==1);
  expect("D4,11,RC,42,2,899,1500,1500,1000,1500,1500,1500,1500,1500","ERR,STALE_TIME");
  expect("D4,12,RC,42,3,1000,1500,1500,800,1500,1500,1500,1500,1500","ERR,CHANNEL");
  expect("D4,13,RC,42,4,1000,1500,1500,1000,1500,1500,1500,1500,1500","OK,RC");
  expect("D4,14,RC,42,4,1000,1500,1500,1000,1500,1500,1500,1500,1500","ERR,STALE_SEQUENCE");
  expect("D4,15,SAVE,42,5,1000,ACCEL,0,1,0,0","ERR,RANGE");
  expect("D4,16,SAVE,42,6,1000,ACCEL,0,nan,0,0","ERR,NUMBER");
  expect("D4,17,SAVE,42,7,1000,MODE,0,2","OK,SAVED,MODE,1,2");
  expect("D4,18,ACT,42,8,1000,ESC_SCHEDULE","OK,SCHEDULED");
  expect("D4,19,GET,MODE","GROUP,MODE,1,2");
  Core next;next.init(&flash,999,"test",true);
  Settings cfg;next.startupSnapshot(cfg);
  assert(cfg.at(SOURCE)==1&&cfg.at(MODE)==2);
  assert(next.bootESC());assert(!next.bootESC());
  Core reboot;reboot.init(&flash,888,"test",true);assert(!reboot.bootESC());
  flash.blobs["SOURCE"][1]^=1;
  Core corrupt;corrupt.init(&flash,123,"test",true);
  corrupt.startupSnapshot(cfg);assert(cfg.at(SOURCE)==2);
  flash.fail=true;
  expect("D4,20,SAVE,42,9,1000,MODE,1,1","ERR,SAVE_UNCERTAIN");
  expect("D4,21,GET,MODE","GROUP,MODE,1,2");
  expect("D4,22,KEEP,42,10,4500","ERR,SESSION",4500);
  assert(c.request(std::string(512,'0'),0,0).empty());
  {
    assert(webOrigin("https://chilchiltrips-boop.github.io"));
    assert(!webOrigin("https://evil.example"));
    Memory f;Core usb;usb.init(&f,123,"PrivateKey123456789",true,"001122334455");
    usb.updateCalibration(CAL_OK,2000,nullptr);
    auto call=[&](std::string req,bool local=true){return usb.request(req,1000,55,local);};
    assert(call("D4,1,INFO",false).find("INFO,AREION_D4,1.0.0,001122334455,0")!=std::string::npos);
    assert(call("D4,2,USBKEY",false).find("ERR,ACCESS")!=std::string::npos);
    assert(call("D4,3,USBCLAIM,123,8",false).find("ERR,SESSION")!=std::string::npos);
    assert(call("D4,4,USBKEY").find("OK,KEY,PrivateKey123456789")!=std::string::npos);
    assert(call("D4,5,USBCLAIM,123,8").find("OK,OWNER,55")!=std::string::npos);
    assert(call("D4,6,KEEP,55,1,1000",false).find("ERR,SESSION")!=std::string::npos);
    assert(call("D4,7,ACT,55,1,1000,SETUP_COMPLETE").find("ERR,SETUP_GROUPS")!=std::string::npos);
    assert(call("D4,8,RC,55,1,1000,1500,1500,1000,1500,1500,1500,1500,1500").find("USB_CONFIG_ONLY")!=std::string::npos);
    assert(call("D4,9,ACT,55,2,1000,FLASH_PREP").find("OK,FLASH_READY")!=std::string::npos);
    Settings copy;assert(usb.inputs(copy).writing);
    assert(call("D4,10,ACT,55,3,1000,GYRO").find("ERR,LOCKED")!=std::string::npos);
  }
  {
    Memory f;Core setup;setup.init(&f,321,"key",true);
    setup.updateCalibration(CAL_OK,2000,nullptr);
    Settings copy;auto state=setup.inputs(copy);Live l;l.imu=true;l.gyro=CAL_OK;
    setup.publish(l,state.epoch);
    assert(!state.setupReady);
    auto call=[&](std::string r){return setup.request(r,1000,64,true);};
    assert(call("D4,1,USBCLAIM,321,7").find("OK,OWNER")!=std::string::npos);
    int seq=0;
    for(int i=0;i<COUNT;i++)if(i!=MODE){
      std::string packet="D4,2,SAVE,64,"+std::to_string(++seq)+",1000,"+specs[i].name+",0";
      for(int j=0;j<specs[i].n;j++)packet+=","+std::to_string(specs[i].init[j]);
      assert(call(packet).find("OK,SAVED")!=std::string::npos);
    }
    assert(call("D4,3,ACT,64,"+std::to_string(++seq)+",1000,SETUP_COMPLETE").find("OK,SETUP_READY")!=std::string::npos);
    assert(setup.inputs(copy).setupReady);
    Core reboot;reboot.init(&f,322,"key",true);assert(reboot.inputs(copy).setupReady);
  }
  std::cout<<"PASS | ownership, stale/duplicate controls, range, complete group, NVS save/reboot, unchanged save, bad storage, one-shot ESC consumption, timeout\n";
}
