#include <ZebjusPpm.h>
#include <DroneWiFiTelemetryV4.h>

DroneWiFiTelemetryV4 Telemetry;
// First boot uses aerion_drone / 12345678. USB at 115200, type WIFI HELP.
// EDIT_KEY is a separate local control key for future D4 clients.


#if __has_include("AreionD4Secrets.h")
#include "AreionD4Secrets.h"
#endif
#ifndef AREION_EDIT_KEY
#define AREION_EDIT_KEY ""
#endif
#ifndef AREION_ESC_CONFIRM_PIN
#define AREION_ESC_CONFIRM_PIN -2
#endif
const char *EDIT_KEY = AREION_EDIT_KEY;
constexpr int ESC_CONFIRM_PIN = AREION_ESC_CONFIRM_PIN; // USB confirmation at boot by default
float AngleStickScale=0.15f, RateStickScale=0.15f, YawStickScale=0.15f;
float AccOffsetX=-0.04f, AccOffsetY=0.02f, AccOffsetZ=0.17f;
bool imuOK=false, calibrating=false;
uint32_t lastLoopStart=0;


ZebjusPpmControl Receiver;
ZebjusPpmControl::Config config;

bool AngleMode = true;
float AngleWeight = 1.0f;
float ModeBlendTime = 0.3f;

#include <Wire.h>
float RatePitch, RateRoll, RateYaw;
float RateCalibrationPitch, RateCalibrationRoll, RateCalibrationYaw;
int RateCalibrationNumber;
uint32_t LoopTimer;
float PIDReturn[]={0, 0, 0};

// === Motor Setup ===
const int MOTOR_PINS[4] = {D0, D1, D2, D3};
const int pwmFreq = 250, pwmResolution = 12;
// === Calibration ===
int maxDuty = 2048, minDuty = 1024;
const long CalibrationSamples = 2000;
// === Motors ===
float MotorInput1=1000, MotorInput2=1000, MotorInput3=1000, MotorInput4=1000;

// === Rate PID ===
float DesiredRateRoll, DesiredRatePitch, DesiredRateYaw;
float ErrorRateRoll, ErrorRatePitch, ErrorRateYaw;
float InputRoll, InputThrottle, InputPitch, InputYaw;
float PrevErrorRateRoll, PrevErrorRatePitch, PrevErrorRateYaw;
float PrevItermRateRoll, PrevItermRatePitch, PrevItermRateYaw;

float AccX, AccY, AccZ;
float AngleRoll, AnglePitch;
float KalmanAngleRoll=0, KalmanUncertaintyAngleRoll=2*2;
float KalmanAnglePitch=0, KalmanUncertaintyAnglePitch=2*2;
float Kalman1DOutput[]={0,0};
float DesiredAngleRoll, DesiredAnglePitch;
float ErrorAngleRoll, ErrorAnglePitch;
float PrevErrorAngleRoll, PrevErrorAnglePitch;
float PrevItermAngleRoll, PrevItermAnglePitch;


// Rate PID values
float PRateRoll=1, PRatePitch=PRateRoll, PRateYaw=1;
float IRateRoll=5, IRatePitch=IRateRoll, IRateYaw=5;
float DRateRoll=0.019, DRatePitch=DRateRoll, DRateYaw=0;
// angle PID values
float PAngleRoll=2; float PAnglePitch=PAngleRoll;
float IAngleRoll=0; float IAnglePitch=IAngleRoll;
float DAngleRoll=0; float DAnglePitch=DAngleRoll;

void kalman_1d(float KalmanState, float KalmanUncertainty, float KalmanInput, float KalmanMeasurement) {
  KalmanState=KalmanState+0.004*KalmanInput;
  KalmanUncertainty=KalmanUncertainty + 0.004 * 0.004 * 4 * 4;
  float KalmanGain=KalmanUncertainty * 1/(1*KalmanUncertainty + 3 * 3);
  KalmanState=KalmanState+KalmanGain * (KalmanMeasurement-KalmanState);
  KalmanUncertainty=(1-KalmanGain) * KalmanUncertainty;
  Kalman1DOutput[0]=KalmanState; 
  Kalman1DOutput[1]=KalmanUncertainty;
}


// === ESC Calibration ===
void escCalibration() {
  for (int i=0; i<4; i++) ledcWrite(MOTOR_PINS[i], maxDuty);
  delay(3000);
  for (int i=0; i<4; i++) ledcWrite(MOTOR_PINS[i], minDuty);
  delay(3000);
}

int16_t readMpuWord() {
  const uint8_t highByteValue = Wire.read();
  const uint8_t lowByteValue = Wire.read();
  return int16_t((uint16_t(highByteValue)<<8) | lowByteValue);
}

bool gyro_signals(void) {
  Wire.beginTransmission(0x68); Wire.write(0x1A); Wire.write(0x05); if (Wire.endTransmission()!=0) return false;
  Wire.beginTransmission(0x68); Wire.write(0x1C); Wire.write(0x10); if (Wire.endTransmission()!=0) return false;
  Wire.beginTransmission(0x68); Wire.write(0x3B); if (Wire.endTransmission()!=0) return false; 
  if (Wire.requestFrom(0x68,6)!=6) return false;
  int16_t AccXLSB = readMpuWord();
  int16_t AccYLSB = readMpuWord();
  int16_t AccZLSB = readMpuWord();
  Wire.beginTransmission(0x68); Wire.write(0x1B); Wire.write(0x8); if (Wire.endTransmission()!=0) return false;                                                   
  Wire.beginTransmission(0x68); Wire.write(0x43); if (Wire.endTransmission()!=0) return false;
  if (Wire.requestFrom(0x68,6)!=6) return false;
  int16_t GyroX=readMpuWord();
  int16_t GyroY=readMpuWord();
  int16_t GyroZ=readMpuWord();
  RateRoll=(float)GyroX/65.5;
  RatePitch=(float)GyroY/65.5;
  RateYaw=(float)GyroZ/65.5;
  AccX=(float)AccXLSB/4096 + AccOffsetX;
  AccY=(float)AccYLSB/4096 + AccOffsetY;
  AccZ=(float)AccZLSB/4096 + AccOffsetZ;
  if (AccX==0 && AccY==0 && AccZ==0) return false;
  AngleRoll=atan(AccY/sqrt(AccX*AccX+AccZ*AccZ))*1/(3.142/180);
  AnglePitch=-atan(AccX/sqrt(AccY*AccY+AccZ*AccZ))*1/(3.142/180);
  return isfinite(AngleRoll) && isfinite(AnglePitch);
}

void pid_equation(float Error, float P , float I, float D, float PrevError, float PrevIterm) {
  float Pterm=P*Error;
  float Iterm=PrevIterm+I*(Error+PrevError)*0.004/2;
  if (Iterm > 400) Iterm=400;
  else if (Iterm <-400) Iterm=-400;
  float Dterm=D*(Error-PrevError)/0.004;
  float PIDOutput= Pterm+Iterm+Dterm;
  if (PIDOutput>400) PIDOutput=400;
  else if (PIDOutput <-400) PIDOutput=-400;
  PIDReturn[0]=PIDOutput;
  PIDReturn[1]=Error;
  PIDReturn[2]=Iterm;
}
void reset_pid(void) {
  PrevErrorRateRoll=0; PrevErrorRatePitch=0; PrevErrorRateYaw=0;
  PrevItermRateRoll=0; PrevItermRatePitch=0; PrevItermRateYaw=0;
  PrevErrorAngleRoll=0; PrevErrorAnglePitch=0;    
  PrevItermAngleRoll=0; PrevItermAnglePitch=0;
}


// Only the loop task writes these flight variables.
void loadFlightSettings() {
  float* pid[] = { &PRateRoll,&PRatePitch,&PRateYaw,&IRateRoll,&IRatePitch,&IRateYaw,
    &DRateRoll,&DRatePitch,&DRateYaw,&PAngleRoll,&PAnglePitch,&IAngleRoll,
    &IAnglePitch,&DAngleRoll,&DAnglePitch };
  for (int i=0;i<15;++i) *pid[i]=Telemetry.setting(dwt::PID,i);
  AngleStickScale=Telemetry.setting(dwt::STICK,0);
  RateStickScale=Telemetry.setting(dwt::STICK,1);
  YawStickScale=Telemetry.setting(dwt::STICK,2);
  ModeBlendTime=Telemetry.setting(dwt::STICK,3);
  AccOffsetX=Telemetry.setting(dwt::ACCEL,0);
  AccOffsetY=Telemetry.setting(dwt::ACCEL,1);
  AccOffsetZ=Telemetry.setting(dwt::ACCEL,2);
  reset_pid();
}

float sums[3]={}, loRate[3]={}, hiRate[3]={};
void startCalibration(){
  calibrating=true; RateCalibrationNumber=0;
  for(int i=0;i<3;i++) sums[i]=0;
  Telemetry.calibration(dwt::CAL_RUNNING,0,RateCalibrationRoll,RateCalibrationPitch,RateCalibrationYaw);
  reset_pid();
}
void calibrationSample(bool good){
  if(!calibrating) return;
  float sample[]={RateRoll,RatePitch,RateYaw};
  const float norm2=AccX*AccX+AccY*AccY+AccZ*AccZ;
  good=good && norm2>0.64f && norm2<1.44f;
  for(int i=0;i<3;i++){
    if(!RateCalibrationNumber) loRate[i]=hiRate[i]=sample[i];
    loRate[i]=fminf(loRate[i],sample[i]);hiRate[i]=fmaxf(hiRate[i],sample[i]);
    if(!isfinite(sample[i])||fabsf(sample[i])>20||hiRate[i]-loRate[i]>5) good=false;
    sums[i]+=sample[i];
  }
  if(good) RateCalibrationNumber++;
  if(!good || RateCalibrationNumber==CalibrationSamples){
    calibrating=false;
    if(good){
      RateCalibrationRoll=sums[0]/CalibrationSamples;
      RateCalibrationPitch=sums[1]/CalibrationSamples;
      RateCalibrationYaw=sums[2]/CalibrationSamples;
      KalmanAngleRoll=AngleRoll; KalmanAnglePitch=AnglePitch;
      KalmanUncertaintyAngleRoll=KalmanUncertaintyAnglePitch=4;
    }
  }
  Telemetry.calibration(calibrating?dwt::CAL_RUNNING:good?dwt::CAL_OK:dwt::CAL_ERROR,
    RateCalibrationNumber,RateCalibrationRoll,RateCalibrationPitch,RateCalibrationYaw);
}

void setup() {
  Serial.begin(115200);
  Serial.println("AREION D4 1.0.0 | WIFI HELP or KEY SHOW");

  config.flightModeChannel = 5;
  config.modeLow = 1400;
  config.modeHigh = 1600;
  config.pin = D10;
  config.expectedChannels = 8;

  config.armHoldMs = 5000;
  config.disarmHoldMs = 1000;
  config.autoDisarmMs = 15000;
  config.signalTimeoutMs = 100;

  config.throttleLow = 1050;
  config.yawRight = 1900;
  config.yawLeft = 1100;

  config.reverse[0] = false;
  config.reverse[1] = false;
  config.reverse[2] = false;
  config.reverse[3] = false;

  if (!Receiver.begin(config)) {
    Serial.println("PPM INIT FAILED");
    Serial.println("PPM unavailable. Check wiring and AP status.");
  }


  Wire.begin();
  Wire.setClock(400000);
  delay(250);
  Wire.beginTransmission(0x68); Wire.write(0x6B); Wire.write(0x00);
  const bool awake=Wire.endTransmission()==0;
  for (int i=0; i<4; i++) {
    if (!ledcAttach(MOTOR_PINS[i], pwmFreq, pwmResolution)) {
      Serial.println("ESC PWM INIT FAILED");
      while(true) delay(100);
    }
  }
  // escCalibration();  // never called on an ordinary boot
  if(!Telemetry.begin(config,EDIT_KEY,ESC_CONFIRM_PIN,escCalibration))
    Serial.println("Wi-Fi service incomplete. Check AP and receiver status.");
  loadFlightSettings();
  startCalibration();
  delay(100);
  while(calibrating){
    imuOK=awake && gyro_signals();
    calibrationSample(imuOK);
    delay(1);
  }
  lastLoopStart=micros();
  LoopTimer=micros();
}

void loop() {
  uint32_t loopStart=micros();
  uint32_t loopUs=loopStart-lastLoopStart;
  lastLoopStart=loopStart;
  if(Telemetry.receiveWiFiData(Receiver,imuOK)) loadFlightSettings();
  if(Telemetry.gyroRequested()) startCalibration();
  const auto& rx=Telemetry.state();
  int Roll=rx.channels[0], Pitch=rx.channels[1], Throttle=rx.channels[2], Yaw=rx.channels[3];
  bool Signal=rx.signalValid;
  if (Signal) AngleMode=Telemetry.angleTarget();
  else if (Telemetry.setting(dwt::SOURCE)==1) AngleMode=Telemetry.angleTarget();
  imuOK=gyro_signals();
  calibrationSample(imuOK);
  const bool Armed=Telemetry.allowOutputs(imuOK && !calibrating);
  if(!imuOK){
    RateRoll=RateCalibrationRoll; RatePitch=RateCalibrationPitch; RateYaw=RateCalibrationYaw;
    AngleRoll=KalmanAngleRoll; AnglePitch=KalmanAnglePitch;
  }

  // Smooth mode transition
  if (!Armed) {
    AngleWeight = AngleMode ? 1.0f : 0.0f;
  }
  else {
    float step = 0.004f / ModeBlendTime;

    if (AngleMode)
      AngleWeight = constrain(AngleWeight + step, 0.0f, 1.0f);
    else
      AngleWeight = constrain(AngleWeight - step, 0.0f, 1.0f);
  }

  RateRoll-=RateCalibrationRoll;
  RatePitch-=RateCalibrationPitch;
  RateYaw-=RateCalibrationYaw;

  kalman_1d(KalmanAngleRoll, KalmanUncertaintyAngleRoll, RateRoll, AngleRoll);
  KalmanAngleRoll=Kalman1DOutput[0]; KalmanUncertaintyAngleRoll=Kalman1DOutput[1];
  kalman_1d(KalmanAnglePitch, KalmanUncertaintyAnglePitch, RatePitch, AnglePitch);
  KalmanAnglePitch=Kalman1DOutput[0]; KalmanUncertaintyAnglePitch=Kalman1DOutput[1];

  DesiredAngleRoll=AngleStickScale*(Roll-1500);
  DesiredAnglePitch=AngleStickScale*(Pitch-1500);
  InputThrottle=Throttle;
  DesiredRateYaw=YawStickScale*(1500-Yaw);

  if (Armed)
  {
    float AngleRateRoll = 0;
    float AngleRatePitch = 0;

    // ===== ANGLE MODE PID =====

    if (AngleWeight > 0.0f)
    {
      ErrorAngleRoll=DesiredAngleRoll-KalmanAngleRoll;
      ErrorAnglePitch=DesiredAnglePitch-KalmanAnglePitch;
      pid_equation(ErrorAngleRoll, PAngleRoll, IAngleRoll, DAngleRoll, PrevErrorAngleRoll, PrevItermAngleRoll);     
      AngleRateRoll = PIDReturn[0]; 
      PrevErrorAngleRoll=PIDReturn[1];
      PrevItermAngleRoll=PIDReturn[2];
      pid_equation(ErrorAnglePitch, PAnglePitch, IAnglePitch, DAnglePitch, PrevErrorAnglePitch, PrevItermAnglePitch);
      AngleRatePitch = PIDReturn[0]; 
      PrevErrorAnglePitch=PIDReturn[1];
      PrevItermAnglePitch=PIDReturn[2];
    }
    else {
      PrevErrorAngleRoll = 0;
      PrevErrorAnglePitch = 0;
      PrevItermAngleRoll = 0;
      PrevItermAnglePitch = 0;
    }

    // ===== RATE MODE STICK INPUT =====

    float StickRateRoll = RateStickScale * (Roll - 1500);
    float StickRatePitch = RateStickScale * (Pitch - 1500);

    // ===== SMOOTH MODE SWITCHING =====

    DesiredRateRoll  = AngleWeight * AngleRateRoll + (1.0f - AngleWeight) * StickRateRoll;
    DesiredRatePitch = AngleWeight * AngleRatePitch +(1.0f - AngleWeight) * StickRatePitch;

    // ===== COMMON RATE PID =====

    ErrorRateRoll = DesiredRateRoll - RateRoll;
    ErrorRatePitch = DesiredRatePitch - RatePitch;
    ErrorRateYaw = DesiredRateYaw - RateYaw;

    pid_equation(ErrorRateRoll, PRateRoll, IRateRoll, DRateRoll, PrevErrorRateRoll, PrevItermRateRoll);
    InputRoll=PIDReturn[0];
    PrevErrorRateRoll=PIDReturn[1]; 
    PrevItermRateRoll=PIDReturn[2];
    pid_equation(ErrorRatePitch, PRatePitch,IRatePitch, DRatePitch, PrevErrorRatePitch, PrevItermRatePitch);
    InputPitch=PIDReturn[0]; 
    PrevErrorRatePitch=PIDReturn[1]; 
    PrevItermRatePitch=PIDReturn[2];
    pid_equation(ErrorRateYaw, PRateYaw,IRateYaw, DRateYaw, PrevErrorRateYaw, PrevItermRateYaw);
    InputYaw=PIDReturn[0]; 
    PrevErrorRateYaw=PIDReturn[1]; 
    PrevItermRateYaw=PIDReturn[2];

    //  Motor mixing
    if (InputThrottle >1800.0f) InputThrottle=1800.0f;
    MotorInput1=1.024f*(InputThrottle+InputRoll-InputPitch+InputYaw);
    MotorInput2=1.024f*(InputThrottle-InputRoll-InputPitch-InputYaw);
    MotorInput3=1.024f*(InputThrottle-InputRoll+InputPitch+InputYaw);
    MotorInput4=1.024f*(InputThrottle+InputRoll+InputPitch-InputYaw);

    MotorInput1=constrain(MotorInput1,1000,1999);
    MotorInput2=constrain(MotorInput2,1000,1999);
    MotorInput3=constrain(MotorInput3,1000,1999);
    MotorInput4=constrain(MotorInput4,1000,1999);

    int ThrottleIdle=1180;
    if(MotorInput1<ThrottleIdle) MotorInput1=ThrottleIdle;
    if(MotorInput2<ThrottleIdle) MotorInput2=ThrottleIdle;
    if(MotorInput3<ThrottleIdle) MotorInput3=ThrottleIdle;
    if(MotorInput4<ThrottleIdle) MotorInput4=ThrottleIdle;

    if(Throttle<=Telemetry.setting(dwt::ARMING,3))
    {  
      MotorInput1=MotorInput2=MotorInput3=MotorInput4=1000; 
      reset_pid();  
    }

    ledcWrite(MOTOR_PINS[0],(int)MotorInput1);
    ledcWrite(MOTOR_PINS[1],(int)MotorInput2);
    ledcWrite(MOTOR_PINS[2],(int)MotorInput3);
    ledcWrite(MOTOR_PINS[3],(int)MotorInput4);
  }
  else {
    MotorInput1 = minDuty;
    MotorInput2 = minDuty;
    MotorInput3 = minDuty;
    MotorInput4 = minDuty;

    for (int i = 0; i < 4; i++) {
      ledcWrite(MOTOR_PINS[i], minDuty);
    }

    reset_pid();
  }

  const float sensorValues[]={RateRoll,RatePitch,RateYaw,AccX,AccY,AccZ,AngleRoll,AnglePitch,
    KalmanAngleRoll,KalmanAnglePitch};
  const int duty[]={int(MotorInput1),int(MotorInput2),int(MotorInput3),int(MotorInput4)};
  Telemetry.sendWiFiData(AngleWeight,AngleMode,sensorValues,duty,loopUs);

  while (micros() - LoopTimer < 4000);
  LoopTimer=micros();
}
