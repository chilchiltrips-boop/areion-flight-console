#include "DwtApConfig.h"
#include <WiFi.h>
#include <cstring>
#include <cstddef>

static constexpr uint32_t AP_RECORD=0x41503401;
uint32_t DwtApConfig::checksum(const Record& r){
  uint32_t x=2166136261u;
  const auto* p=reinterpret_cast<const unsigned char*>(&r);
  for(size_t i=0;i<offsetof(Record,check);++i) x=(x^p[i])*16777619u;
  return x;
}
bool DwtApConfig::valid(const char* s,size_t lo,size_t hi){
  if(!s) return false;
  size_t n=strlen(s);
  if(n<lo||n>hi||s[0]==' '||s[n-1]==' ') return false;
  for(size_t i=0;i<n;i++) if(s[i]<32||s[i]>126) return false;
  return true;
}
bool DwtApConfig::verified(const Record& r){
  return r.format==AP_RECORD && r.check==checksum(r) && r.name[32]==0 && r.pass[63]==0 &&
         valid(r.name,1,32)&&valid(r.pass,8,63);
}
void DwtApConfig::assign(char* p,size_t capacity,const char* s){
  memset(p,0,capacity);
  memcpy(p,s,strlen(s));
}
bool DwtApConfig::start(const char* ssid,const char* pass){
  if(!valid(ssid,1,32)||!valid(pass,8,63)) return false;
  initial.format=AP_RECORD;
  assign(initial.name,sizeof initial.name,ssid);
  assign(initial.pass,sizeof initial.pass,pass);
  initial.check=checksum(initial);
  saved=initial;
  nvs=prefs.begin("dwt-ap4",false);
  corrupt=!nvs;
  if(nvs&&prefs.isKey("network")){
    Record r{};
    if(prefs.getBytesLength("network")==sizeof r&&prefs.getBytes("network",&r,sizeof r)==sizeof r&&verified(r))
      saved=r;
    else corrupt=true;
  }
  draft=saved;
  if(corrupt) return false; // fail closed, permit recovery over USB
  active=saved;
  ready=WiFi.mode(WIFI_AP)&&WiFi.softAP(active.name,active.pass,1,0,1);
  if(ready) WiFi.setSleep(false);
  return ready;
}
bool DwtApConfig::store(){
  if(!nvs||!valid(draft.name,1,32)||!valid(draft.pass,8,63))return false;
  draft.check=checksum(draft);
  if(!corrupt&&prefs.isKey("network")&&!memcmp(&draft,&saved,sizeof draft))return true;
  Record back{};
  if(prefs.putBytes("network",&draft,sizeof draft)!=sizeof draft||
     prefs.getBytesLength("network")!=sizeof back||
     prefs.getBytes("network",&back,sizeof back)!=sizeof back||
     !verified(back)||memcmp(&draft,&back,sizeof draft)){
    corrupt=true;return false;
  }
  saved=back;corrupt=false;return true;
}
const char* DwtApConfig::readLine(Stream& io){
  if(clearNext){memset(line,0,sizeof line);clearNext=false;}
  if((count||overflow)&&uint32_t(millis()-lastByte)>10000){
    memset(line,0,sizeof line);count=0;overflow=false;
  }
  for(int budget=48;budget>0&&io.available()>0;--budget){
    int c=io.read();if(c<0)break;
    lastByte=millis();
    if(c=='\n'||c=='\r'){
      if(!count&&!overflow)continue;
      line[count]=0;count=0;clearNext=true;
      if(overflow){overflow=false;return "!";}
      return line;
    }
    if(c<32||c>126||count>=sizeof(line)-1) overflow=true;
    else if(!overflow)line[count++]=char(c);
  }
  return nullptr;
}
void DwtApConfig::command(const char* cmd,Stream& io,bool writable){
  if(!strcmp(cmd,"WIFI HELP")||!strcmp(cmd,"HELP")){
    io.println("WIFI SHOW | WIFI NAME <ssid> | WIFI PASS <password> | WIFI SAVE");
    io.println("WIFI CANCEL | WIFI RESET (stage defaults) | WIFI HELP | KEY SHOW");
    io.println("SAVE while disarmed, then power cycle. Passwords are never printed.");
    return;
  }
  if(!strcmp(cmd,"WIFI SHOW")){
    io.print("Active SSID = ");io.println(ready?active.name:"[AP offline]");
    io.print("Saved SSID = ");io.println(corrupt?"[storage error]":saved.name);
    io.print("Draft SSID = ");io.println(draft.name);
    io.println("Max stations = 1");
    if(strcmp(draft.name,saved.name)||strcmp(draft.pass,saved.pass))io.println("Draft has unsaved changes");
    if(ready&&(strcmp(saved.name,active.name)||strcmp(saved.pass,active.pass)))io.println("Restart required");
    return;
  }
  if(!writable){io.println("ERR LOCKED. Disarm and wait for calibration.");return;}
  if(!strncmp(cmd,"WIFI NAME ",10)||!strncmp(cmd,"WIFI SSID ",10)||!strncmp(cmd,"WIFI USER ",10)){
    if(!valid(cmd+10,1,32)){io.println("ERR SSID 1-32 printable ASCII characters");return;}
    assign(draft.name,sizeof draft.name,cmd+10);
    io.println("OK name staged. Use WIFI SAVE.");
  }else if(!strncmp(cmd,"WIFI PASS ",10)||!strncmp(cmd,"WIFI PASSWORD ",14)){
    const char* p=cmd+(cmd[9]==' '?10:14);
    if(!valid(p,8,63)){io.println("ERR password 8-63 printable ASCII characters");return;}
    assign(draft.pass,sizeof draft.pass,p);
    io.println("OK password staged. Use WIFI SAVE.");
  }else if(!strcmp(cmd,"WIFI CANCEL")){
    draft=saved;io.println("OK draft cancelled.");
  }else if(!strcmp(cmd,"WIFI RESET")){
    draft=initial;io.println("OK defaults staged. Use WIFI SAVE.");
  }else if(!strcmp(cmd,"WIFI SAVE")){
    if(store())io.println("OK saved and verified. Restart the board while disarmed.");
    else io.println("ERR WiFi storage unverified. Check NVS before use.");
  }else io.println("ERR unknown or malformed line. Type WIFI HELP.");
}
