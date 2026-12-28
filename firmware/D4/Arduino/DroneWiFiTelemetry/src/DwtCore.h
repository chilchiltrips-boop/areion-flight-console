#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string>
#include "ZebjusRcState.h"
#ifdef ARDUINO
#include <freertos/FreeRTOS.h>
#else
#include <mutex>
#endif
namespace dwt {
bool webOrigin(const char* origin);
enum Group { SOURCE, MODE, PID, STICK, RX, ARMING, ACCEL, COUNT };
struct Spec {
  const char *name; int n; bool integral; float init[15],lo[15],hi[15];
};
extern const Spec specs[COUNT];
struct Values { float v[15]{}; };
struct Settings {
  Values groups[COUNT];
  uint32_t rev[COUNT]{}, generation=1;
  float at(Group g,int i=0) const { return groups[g].v[i]; }
  Settings();
};
enum Cal { CAL_IDLE, CAL_RUNNING, CAL_OK, CAL_ERROR };
enum Esc { ESC_OFF, ESC_WAIT, ESC_ACTIVE, ESC_DONE, ESC_ABORTED, ESC_FAILED, ESC_REQUESTED };
struct Live {
  ZebjusRcState::State rc;
  bool angle=true, imu=false, failsafe=false;
  float weight=1, sensors[10]{}, bias[3]{};
  int motors[4]{};
  uint32_t dt=0, overruns=0, sample=0, applied=0;
  int gyro=CAL_RUNNING, samples=0;
};
struct Frame {
  uint16_t ch[8]{};
  uint32_t time=0, sequence=0;
  bool valid=false;
};
struct Inputs {
  Frame frame;
  uint32_t epoch=1, gateTime=0, gateId=0;
  int apMode=1;
  bool writing=false, gyroRequest=false,storageReady=false,setupReady=false;
};
class Flash {
public:
  virtual bool write(const char* key,const void* data,size_t length)=0;
  virtual bool read(const char* key,void* data,size_t length)=0;
  virtual bool exists(const char* key)=0;
  virtual ~Flash()=default;
};
class Guard;
class Lock {
  friend class Guard;
#ifdef ARDUINO
  portMUX_TYPE m = portMUX_INITIALIZER_UNLOCKED;
#else
  std::mutex m;
#endif
};
class Guard {
  Lock& lock;
public:
  explicit Guard(Lock& l):lock(l) {
#ifdef ARDUINO
    portENTER_CRITICAL(&lock.m);
#else
    lock.m.lock();
#endif
  }
  ~Guard() {
#ifdef ARDUINO
    portEXIT_CRITICAL(&lock.m);
#else
    lock.m.unlock();
#endif
  }
};
class Core {
public:
  // init, bootESC and finishESC run before network processing starts.
  void init(Flash* f,uint32_t bootId,const char* key,bool hasEscPin,const char* deviceId="unknown");
  bool bootESC();
  void finishESC(bool success);
  // Serialized by the transport task(s). No flash or packets in the FC loop.
  std::string request(const std::string& data,uint32_t now,uint32_t randomToken,bool usb=false);
  void tick(uint32_t now);
  bool serialAccess(bool saving);
  void serialDone();
  // Only the FC task calls these functions.
  Inputs inputs(Settings& copy);
  bool publish(const Live& sample,uint32_t epoch);
  void resetGate(uint32_t id);
  void updateCalibration(int state,int count,const float* bias);
  void startupSnapshot(Settings& out);
private:
  Lock mux;
  Settings cfg;
  Inputs in;
  Live live;
  Flash *store=nullptr;
  bool storage=false,escPin=false,pending=false;
  int esc=ESC_OFF;
  uint32_t boot=0,token=0,ownerAt=0,nonce=0,lastSeq=0,lastCtrl=0;
  bool ownerUsb=false;
  std::string password,device,previous,reply;
  void clearStream();
  bool writeGroup(int g,const Values& v,uint32_t rev);
  bool saveEsc(int state);
  std::string snapshot();
  std::string execute(const char* op,char** a,int n,uint32_t now,uint32_t stamp,uint32_t seq);
};
}
