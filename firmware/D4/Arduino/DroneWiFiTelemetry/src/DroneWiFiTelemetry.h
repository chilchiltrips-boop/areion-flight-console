#ifndef DRONE_WIFI_TELEMETRY_H
#define DRONE_WIFI_TELEMETRY_H

#include <Arduino.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include "DwtApConfig.h"

struct DronePIDValues {
  float PRateRoll,PRatePitch,PRateYaw;
  float IRateRoll,IRatePitch,IRateYaw;
  float DRateRoll,DRatePitch,DRateYaw;
  float PAngleRoll,PAnglePitch;
  float IAngleRoll,IAnglePitch;
  float DAngleRoll,DAnglePitch;
};

struct DroneAltitudePIDValues {
  float PVelocityVertical,IVelocityVertical,DVelocityVertical,PAltitude;
  DroneAltitudePIDValues(float pVel=3.0f,float iVel=0.5f,float dVel=0.0f,float pAlt=1.0f): PVelocityVertical(pVel),IVelocityVertical(iVel),DVelocityVertical(dVel),PAltitude(pAlt) {}
};

struct DroneCalibrationValues {
  float accelOffsetX=0.0f,accelOffsetY=0.0f,accelOffsetZ=0.0f;
  float accelScaleX=1.0f,accelScaleY=1.0f,accelScaleZ=1.0f;
  float levelTrimRoll=0.0f,levelTrimPitch=0.0f;
  bool accelCalibrated=false,levelCalibrated=false;
};

enum DroneCalibrationCommandType : uint8_t { CAL_CMD_NONE=0,CAL_CMD_IMU_TEST,CAL_CMD_GYRO,CAL_CMD_LEVEL,CAL_CMD_RESET,CAL_CMD_ACC_START,CAL_CMD_ACC_CAPTURE,CAL_CMD_ACC_CANCEL,CAL_CMD_ACC_OFFSET_SAVE };

enum DroneESCCommandType : uint8_t { ESC_CMD_NONE=0,ESC_CMD_SCHEDULE,ESC_CMD_CANCEL };
enum DroneESCResult : uint8_t { ESC_RESULT_NONE=0,ESC_RESULT_SCHEDULED=1,ESC_RESULT_COMPLETED=2,ESC_RESULT_CANCELLED=3 };
struct DroneESCCommand { DroneESCCommandType type=ESC_CMD_NONE; };

enum DroneAccelPosition : uint8_t { ACC_POS_NONE=0,ACC_POS_LEVEL,ACC_POS_RIGHT,ACC_POS_LEFT,ACC_POS_NOSE_DOWN,ACC_POS_NOSE_UP,ACC_POS_UPSIDE_DOWN };
struct DroneCalibrationCommand { DroneCalibrationCommandType type=CAL_CMD_NONE; DroneAccelPosition position=ACC_POS_NONE; float valueX=0.0f,valueY=0.0f,valueZ=0.0f; };

struct DroneFlightTrimValues { float roll=0.0f,pitch=0.0f; bool saved=false; };
struct DroneLiveDiagnostics {
  uint8_t mode=0; int chRoll=1500,chPitch=1500,chThrottle=1000,chYaw=1500,chArm=1000,chFlightMode=1000;
  bool armed=false,controlValid=false,failsafe=true; uint8_t stopReason=0,imuFailCount=0; unsigned long controlAgeMs=0;
  float rawAccX=0.0f,rawAccY=0.0f,rawAccZ=0.0f,accX=0.0f,accY=0.0f,accZ=0.0f,accMag=0.0f;
  float desiredAngleRoll=0.0f,desiredAnglePitch=0.0f,accelAngleRoll=0.0f,accelAnglePitch=0.0f,kalmanRoll=0.0f,kalmanPitch=0.0f,flightRoll=0.0f,flightPitch=0.0f,angleErrorRoll=0.0f,angleErrorPitch=0.0f;
  float desiredRateRoll=0.0f,desiredRatePitch=0.0f,desiredRateYaw=0.0f,rateRoll=0.0f,ratePitch=0.0f,rateYaw=0.0f,rateErrorRoll=0.0f,rateErrorPitch=0.0f,rateErrorYaw=0.0f;
  float pidOutputRoll=0.0f,pidOutputPitch=0.0f,pidOutputYaw=0.0f;
  float anglePRoll=0.0f,angleIRoll=0.0f,angleDRoll=0.0f,anglePPitch=0.0f,angleIPitch=0.0f,angleDPitch=0.0f;
  float ratePRoll=0.0f,rateIRoll=0.0f,rateDRoll=0.0f,ratePPitch=0.0f,rateIPitch=0.0f,rateDPitch=0.0f,ratePYaw=0.0f,rateIYaw=0.0f,rateDYaw=0.0f;
  float accelTrustRoll=1.0f,accelTrustPitch=1.0f,effectiveKalmanRRoll=3.0f,effectiveKalmanRPitch=3.0f;
  bool accelRejectedRoll=false,accelRejectedPitch=false,rateIEnabled=false,antiWindupActive=false,motorSaturatedLow=false,motorSaturatedHigh=false;
  int motor1=1024,motor2=1024,motor3=1024,motor4=1024;
  float gyroBiasRoll=0.0f,gyroBiasPitch=0.0f,gyroBiasYaw=0.0f; unsigned long imuErrorCount=0;
};

struct DroneDiagnosticConfig {
  uint16_t firmwareMajor=2,firmwareMinor=0,firmwarePatch=2; uint32_t loopPeriodUs=4000,imuI2CSpeed=400000;
  uint16_t telemetryIntervalMs=50,statusIntervalMs=200,failsafeTimeoutMs=300; uint8_t imuFailLimit=5;
  float angleStickScale=0.10f,rateStickScale=0.15f,maxAngleRate=150.0f,kalmanProcessNoise=4.0f,kalmanMeasurementNoise=3.0f,kalmanFlightMeasurementNoise=6.0f,kalmanInitialUncertainty=4.0f;
  float accTrustFullMagError=0.08f,accTrustRejectMagError=0.30f,accTrustFullInnovation=8.0f,accTrustRejectInnovation=25.0f;
  float pidIEnableThrottle=1250.0f,rateILimit=120.0f,angleILimit=30.0f,pidOutputLimit=400.0f,throttleMaxUs=1800.0f,pwmScale=1.024f; uint16_t pwmFreq=250; uint8_t pwmResolution=12;
  int motorStopDuty=1024,motorIdleDuty=1208,motorMaxDuty=2047,escMinDuty=1024,escMaxDuty=2048;
  uint16_t accCalSamples=400,levelCalSamples=400; float calStillRateLimit=5.0f;
  uint8_t imuAddress=0x6A,imuCtrl1XL=0x7E,imuCtrl2G=0x78,imuCtrl6C=0x07,imuCtrl8XL=0x80; float imuAccSensitivity=0.000244f,imuGyroSensitivity=0.035f;
};

enum DroneTrimCommandType : uint8_t { TRIM_CMD_NONE=0,TRIM_CMD_APPLY,TRIM_CMD_SAVE,TRIM_CMD_RESET };
struct DroneTrimCommand { DroneTrimCommandType type=TRIM_CMD_NONE; float roll=0.0f,pitch=0.0f; };

class DroneWiFiTelemetry {
public:
  static constexpr int MAX_VALUES=8;
  DroneWiFiTelemetry(const char *ssid=DwtApConfig::DefaultName,const char *password=DwtApConfig::DefaultPass,int port=8080);
  // For older sketches, call from a disarmed maintenance loop.
  void wifiConsole(Stream& port,bool armed){
    const char* cmd=_apConfig.readLine(port);
    if(cmd)_apConfig.command(cmd,port,!armed);
  }
  bool begin();

  void setValueDigitsAndLength(int valueDigits,int expectedArrayLength); void setFailsafeTimeout(unsigned long timeoutMs); void processPackets();
  const int *getValues() const; int getArrayLength() const; unsigned long getLastPacketAge() const; IPAddress localIP() const; bool controlValid() const; bool failsafeActive() const;
  void setMaxPacketsPerProcess(uint8_t maxPackets);

  void setTelemetryInterval(unsigned long intervalMs);
  bool sendTelemetry(float RateRoll,float RatePitch,float RateYaw,float AccX,float AccY,float AccZ,float AngleRoll,float AnglePitch);
  bool sendTelemetry(float RateRoll,float RatePitch,float RateYaw,float AccX,float AccY,float AccZ,float KalmanRoll,float KalmanPitch,float FlightRoll,float FlightPitch);
  bool sendAltitudeTelemetry(uint8_t mode,float baroAltitude,float kalmanAltitude,float verticalVelocity,float accZInertial,float desiredVerticalVelocity,float targetAltitude,float baseThrottle,float inputThrottle,float verticalPIDOutput,bool baroHealthy,bool groundTracking);
  bool sendControlDiagnostics(uint8_t mode,int chRoll,int chPitch,float desiredAngleRoll,float desiredAnglePitch,float accelAngleRoll,float accelAnglePitch,float kalmanRoll,float kalmanPitch,float flightRoll,float flightPitch,float angleErrorRoll,float angleErrorPitch,float desiredRateRoll,float desiredRatePitch,float rateRoll,float ratePitch,float rateErrorRoll,float rateErrorPitch,float pidOutputRoll,float pidOutputPitch);
  bool sendFullDiagnostics(const DroneLiveDiagnostics &d); bool readDiagnosticConfigRequest(); bool sendDiagnosticConfig(const DroneDiagnosticConfig &config);
  void setStatusInterval(unsigned long intervalMs);
  bool sendStatus(bool armed,bool controlValid,bool failsafe,unsigned long controlAgeMs,uint8_t imuFailCount,unsigned long loopOverruns,uint8_t stopReason,int throttle,int motor1,int motor2,int motor3,int motor4);
  bool sendEvent(const char *level,const char *code,long value=0);

  void setCurrentPID(const DronePIDValues &pid);
  void setCurrentPID(float PRateRoll,float PRatePitch,float PRateYaw,float IRateRoll,float IRatePitch,float IRateYaw,float DRateRoll,float DRatePitch,float DRateYaw,float PAngleRoll,float PAnglePitch,float IAngleRoll,float IAnglePitch,float DAngleRoll,float DAnglePitch);
  bool loadPID(DronePIDValues &pid);
  bool loadPID(float &PRateRoll,float &PRatePitch,float &PRateYaw,float &IRateRoll,float &IRatePitch,float &IRateYaw,float &DRateRoll,float &DRatePitch,float &DRateYaw,float &PAngleRoll,float &PAnglePitch,float &IAngleRoll,float &IAnglePitch,float &DAngleRoll,float &DAnglePitch);
  bool readPID(DronePIDValues &pid);
  bool readPID(float &PRateRoll,float &PRatePitch,float &PRateYaw,float &IRateRoll,float &IRatePitch,float &IRateYaw,float &DRateRoll,float &DRatePitch,float &DRateYaw,float &PAngleRoll,float &PAnglePitch,float &IAngleRoll,float &IAnglePitch,float &DAngleRoll,float &DAnglePitch);
  bool hasNewPID() const; bool hasSavedPID() const; void setPIDChangesAllowed(bool allowed); bool sendCurrentPID();

  // Vertical velocity + altitude-hold controller tuning.
  void setCurrentAltitudePID(const DroneAltitudePIDValues &pid);
  bool loadAltitudePID(DroneAltitudePIDValues &pid); bool readAltitudePID(DroneAltitudePIDValues &pid);
  void setAltitudePIDChangesAllowed(bool allowed); bool sendCurrentAltitudePID();

  // Unified Angle + Rate + Vertical PID protocol used by the GUI.
  bool sendCurrentAllPID();

  // Saved flight-mode preference. Default is ANGLE (1000).
  bool saveFlightMode(int modeValue); bool loadFlightMode(int &modeValue); bool sendSavedFlightMode();

  // Calibration protocol + NVS persistence.
  void setCalibrationChangesAllowed(bool allowed); bool calibrationChangesAllowed() const { return _calibrationChangesAllowed; }
  bool readCalibrationCommand(DroneCalibrationCommand &command); bool hasCalibrationCommand() const { return _newCalibrationCommand; }
  void setCurrentCalibration(const DroneCalibrationValues &values); DroneCalibrationValues getCurrentCalibration() const { return _currentCalibration; }
  bool loadCalibration(DroneCalibrationValues &values); bool saveCalibration(const DroneCalibrationValues &values); bool resetCalibrationStorage();
  bool hasSavedCalibration() const { return _savedCalibrationAvailable; }
  bool sendCalibrationValues(); bool sendCalibrationStatus(); bool sendCalibrationAck(const char *action,const char *detail="OK"); bool sendCalibrationProgress(const char *position,uint8_t completed,uint8_t total,const char *detail="CAPTURED"); bool sendCalibrationError(const char *action,const char *reason);
  static const char *accelPositionName(DroneAccelPosition position);

  // ESC calibration: GUI schedules a one-shot calibration for the next power-on.
  // This reproduces the old boot-time MAX->MIN endpoint calibration without sending
  // a live full-throttle signal from a normally-running flight controller.
  void setESCChangesAllowed(bool allowed); bool escChangesAllowed() const { return _escChangesAllowed; }
  bool readESCCommand(DroneESCCommand &command); bool hasESCCommand() const { return _newESCCommand; }
  bool loadESCCalibrationState(); bool scheduleESCCalibration(); bool cancelESCCalibration(); bool consumeScheduledESCCalibration(); bool markESCCalibrationCompleted();
  bool escCalibrationScheduled() const { return _escCalibrationScheduled; } DroneESCResult escLastResult() const { return _escLastResult; }
  bool sendESCStatus(); bool sendESCAck(const char *action,const char *detail="OK"); bool sendESCProgress(const char *phase,uint8_t percent); bool sendESCError(const char *action,const char *reason);

  // Flight trim: runtime apply can be used while tuning; SAVE/RESET safety is enforced by the main flight controller.
  bool readTrimCommand(DroneTrimCommand &command); bool hasTrimCommand() const { return _newTrimCommand; }
  void setCurrentTrim(const DroneFlightTrimValues &values); DroneFlightTrimValues getCurrentTrim() const { return _currentTrim; }
  bool loadFlightTrim(DroneFlightTrimValues &values); bool saveFlightTrim(const DroneFlightTrimValues &values); bool resetFlightTrimStorage();
  bool hasSavedFlightTrim() const { return _savedTrimAvailable; }
  bool sendTrimValues(); bool sendTrimAck(const char *action,const char *detail="OK"); bool sendTrimError(const char *action,const char *reason);

private:
  static constexpr int PACKET_BUFFER_SIZE=384; static constexpr uint8_t PID_STORAGE_VERSION=1,ALT_PID_STORAGE_VERSION=1,MODE_STORAGE_VERSION=1,CAL_STORAGE_VERSION=2,ESC_STORAGE_VERSION=1,TRIM_STORAGE_VERSION=1;
  DwtApConfig _apConfig;
  const char *_ssid; const char *_password; int _port;
  int _valueDigits,_expectedArrayLength,_arrayLength,_values[MAX_VALUES];
  unsigned long _lastControlPacketMs,_failsafeTimeoutMs; bool _failsafeActive;
  DronePIDValues _currentPID,_pendingPID; bool _pidInitialized,_newPIDAvailable,_savedPIDAvailable,_pidChangesAllowed;
  DroneAltitudePIDValues _currentAltitudePID,_pendingAltitudePID; bool _altitudePIDInitialized,_newAltitudePIDAvailable,_savedAltitudePIDAvailable,_altitudePIDChangesAllowed;
  int _savedFlightModeValue; bool _savedFlightModeAvailable;
  DroneCalibrationValues _currentCalibration; DroneCalibrationCommand _pendingCalibrationCommand; bool _calibrationInitialized,_newCalibrationCommand,_savedCalibrationAvailable,_calibrationChangesAllowed;
  DroneESCCommand _pendingESCCommand; bool _newESCCommand,_escChangesAllowed,_escStateLoaded,_escCalibrationScheduled; DroneESCResult _escLastResult;
  DroneFlightTrimValues _currentTrim; DroneTrimCommand _pendingTrimCommand; bool _trimInitialized,_newTrimCommand,_savedTrimAvailable; bool _diagnosticConfigRequested;
  IPAddress _clientIP; uint16_t _clientPort; bool _clientKnown;
  unsigned long _telemetryIntervalMs,_lastTelemetryMs,_statusIntervalMs,_lastStatusMs; uint8_t _maxPacketsPerProcess; WiFiUDP _udp;

  void setSafeDefaults(); void applyFailsafeIfNeeded(); void rememberClient();
  bool parsePacket(char *packet); bool parseControlPacket(char *packet); bool parseDelimitedControl(char *packet); bool parseFixedWidthControl(const char *packet); bool parsePIDPacket(char *packet,bool saveRequested); bool parseAltitudePIDPacket(char *packet,bool saveRequested); bool parseAllPIDPacket(char *packet,bool saveRequested); bool parseModePacket(char *packet); bool parseCalibrationPacket(char *packet); bool parseESCPacket(char *packet); bool parseTrimPacket(char *packet);
  void applyControlValues(const int *parsed,int count); bool validatePID(const DronePIDValues &pid) const; bool savePIDToNVS(const DronePIDValues &pid); bool loadPIDFromNVS(DronePIDValues &pid);
  bool validateAltitudePID(const DroneAltitudePIDValues &pid) const; bool saveAltitudePIDToNVS(const DroneAltitudePIDValues &pid); bool loadAltitudePIDFromNVS(DroneAltitudePIDValues &pid); bool sendAltitudePIDError(const char *reason);
  bool validateFlightModeValue(int modeValue) const; bool saveFlightModeToNVS(int modeValue); bool loadFlightModeFromNVS(int &modeValue); bool sendModeError(const char *reason);
  bool validateCalibration(const DroneCalibrationValues &values) const; bool saveCalibrationToNVS(const DroneCalibrationValues &values); bool loadCalibrationFromNVS(DroneCalibrationValues &values);
  bool saveESCStateToNVS(); bool loadESCStateFromNVS(); bool validateTrim(const DroneFlightTrimValues &values) const; bool saveTrimToNVS(const DroneFlightTrimValues &values); bool loadTrimFromNVS(DroneFlightTrimValues &values);
  void copyPIDToReferences(const DronePIDValues &pid,float &PRateRoll,float &PRatePitch,float &PRateYaw,float &IRateRoll,float &IRatePitch,float &IRateYaw,float &DRateRoll,float &DRatePitch,float &DRateYaw,float &PAngleRoll,float &PAnglePitch,float &IAngleRoll,float &IAnglePitch,float &DAngleRoll,float &DAnglePitch) const;
  bool sendTextPacket(const char *packet); bool sendPIDError(const char *reason); static DroneAccelPosition parseAccelPosition(const char *token);
};

#endif
