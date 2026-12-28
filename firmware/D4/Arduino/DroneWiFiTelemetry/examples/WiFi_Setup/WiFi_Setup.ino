// Standalone USB configuration and one-station Wi-Fi test. No motor outputs.
// The F450_Areion sketch reads the same saved Wi-Fi record.
#include <DwtApConfig.h>
DwtApConfig network;
void setup(){
  Serial.begin(115200);
  if(!network.start()) Serial.println("AP unavailable. Use WIFI SHOW or WIFI RESET then WIFI SAVE.");
  Serial.println("Use WIFI HELP at 115200 baud, Newline.");
}
void loop(){
  const char* command=network.readLine(Serial);
  if(command) network.command(command,Serial,true);
  delay(2);
}
