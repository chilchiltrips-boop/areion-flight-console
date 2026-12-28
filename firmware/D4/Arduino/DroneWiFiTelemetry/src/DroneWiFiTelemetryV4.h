#pragma once
#include <Arduino.h>
#include <ZebjusPpm.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <Preferences.h>
#include <esp_http_server.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include "DwtCore.h"
#include "DwtApConfig.h"

class DroneWiFiTelemetryV4 : private dwt::Flash {
#ifdef DWT_HOST_TEST
  friend struct TestBoard;
#endif
public:
  // Lifetime: global instance. Configuration/RC methods belong to the FC task.
  bool begin(const ZebjusPpmControl::Config& base,const char* editKey,
             int confirmPin=-1,void (*escProcedure)()=nullptr,uint16_t udpPort=8080){
    return begin(DwtApConfig::DefaultName,DwtApConfig::DefaultPass,editKey,base,confirmPin,escProcedure,udpPort);
  }
  bool begin(const char* ssid,const char* password,const char* editKey,
             const ZebjusPpmControl::Config& base,int confirmPin=-1,
             void (*escProcedure)()=nullptr,uint16_t udpPort=8080);
  bool receiveWiFiData(ZebjusPpmControl& ppm,bool imuHealthy);
  const ZebjusRcState::State& state() const {return rc.state();}
  bool angleTarget() const;
  float setting(dwt::Group group,int index=0) const {return settings.at(group,index);}
  bool gyroRequested() const {return input.gyroRequest;}
  bool apReady() const {return ap;}
  void calibration(int status,int count,float roll,float pitch,float yaw);
  bool allowOutputs(bool healthy);
  void sendWiFiData(float weight,bool angle,const float* imu,const int* motors,uint32_t loopUs);
private:
  DwtApConfig network;
  void serialPoll();
  dwt::Core core;
  dwt::Settings settings;
  dwt::Inputs input;
  dwt::Live live;
  ZebjusRcState rc;
  ZebjusPpmControl::Config baseConfig;
  uint32_t previousEpoch=0;
  bool ap=false,udpOK=false;
  Preferences prefs;
  WiFiUDP udp;
  httpd_handle_t http=nullptr;
  SemaphoreHandle_t networkLock=nullptr;
  bool write(const char*,const void*,size_t) override;
  bool read(const char*,void*,size_t) override;
  bool exists(const char*) override;
  static void pump(void*);
  static esp_err_t post(httpd_req_t*);
  static esp_err_t page(httpd_req_t*);

  bool route(const char*,httpd_method_t,esp_err_t (*)(httpd_req_t*));
  std::string dispatch(const std::string&,bool usb=false);
  std::string serialReply;
  size_t serialSent=0;
  uint32_t serialAt=0;
};
