#pragma once
#include <Arduino.h>
#include <Preferences.h>

// One station per SoftAP. Credentials are a single NVS record, applied at boot.
class DwtApConfig {
 public:
  static constexpr const char* DefaultName="aerion_drone";
  static constexpr const char* DefaultPass="12345678";
  bool start(const char* defaultName=DefaultName,const char* defaultPass=DefaultPass);
  const char* readLine(Stream& port);
  void command(const char* line,Stream& port,bool writable);
  const char* name() const {return active.name;}
 private:
  struct Record {uint32_t format; char name[33],pass[64];uint8_t reserved[3];uint32_t check;};
  Record initial{},active{},saved{},draft{};
  bool ready=false,nvs=false,corrupt=false;
  char line[512]{};
  size_t count=0;
  bool overflow=false,clearNext=false;
  uint32_t lastByte=0;
  static uint32_t checksum(const Record&);
  static bool valid(const char* value,size_t lo,size_t hi);
  static bool verified(const Record&);
  static void assign(char*,size_t,const char*);
  bool store();
  Preferences prefs;
};
