#include "DroneWiFiTelemetry.h"

#include <Preferences.h>
#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

namespace {
constexpr const char *PID_NAMESPACE = "wifiRxPID";
constexpr const char *ALT_PID_NAMESPACE = "wifiRxALT";
constexpr const char *MODE_NAMESPACE = "wifiRxMODE";
constexpr const char *CAL_NAMESPACE = "wifiRxCAL";
constexpr const char *ESC_NAMESPACE = "wifiRxESC";
constexpr const char *TRIM_NAMESPACE = "wifiRxTRIM";
}

DroneWiFiTelemetry::DroneWiFiTelemetry(const char *ssid, const char *password, int port)
    : _ssid(ssid),
      _password(password),
      _port(port),
      _valueDigits(4),
      _expectedArrayLength(6),
      _arrayLength(6),
      _lastControlPacketMs(0),
      _failsafeTimeoutMs(200),
      _failsafeActive(true),
      _currentPID{},
      _pendingPID{},
      _pidInitialized(false),
      _newPIDAvailable(false),
      _savedPIDAvailable(false),
      _pidChangesAllowed(false),
      _currentAltitudePID{},
      _pendingAltitudePID{},
      _altitudePIDInitialized(false),
      _newAltitudePIDAvailable(false),
      _savedAltitudePIDAvailable(false),
      _altitudePIDChangesAllowed(false),
      _savedFlightModeValue(1000),
      _savedFlightModeAvailable(false),
      _currentCalibration{},
      _pendingCalibrationCommand{},
      _calibrationInitialized(false),
      _newCalibrationCommand(false),
      _savedCalibrationAvailable(false),
      _calibrationChangesAllowed(false),
      _pendingESCCommand{},
      _newESCCommand(false),
      _escChangesAllowed(false),
      _escStateLoaded(false),
      _escCalibrationScheduled(false),
      _escLastResult(ESC_RESULT_NONE),
      _currentTrim{},
      _pendingTrimCommand{},
      _trimInitialized(false),
      _newTrimCommand(false),
      _savedTrimAvailable(false),
      _diagnosticConfigRequested(false),
      _clientIP(),
      _clientPort(0),
      _clientKnown(false),
      _telemetryIntervalMs(50),
      _lastTelemetryMs(0),
      _statusIntervalMs(200),
      _lastStatusMs(0),
      _maxPacketsPerProcess(2) {
  setSafeDefaults();
}

bool DroneWiFiTelemetry::begin() {
  const bool apStarted = _apConfig.start(_ssid,_password);
  const bool udpStarted = apStarted && (_udp.begin(_port) == 1);

  _lastControlPacketMs = 0;
  _failsafeActive = true;
  _newPIDAvailable = false;
  _newAltitudePIDAvailable = false;
  _newCalibrationCommand = false;
  _newESCCommand = false;
  _newTrimCommand = false;
  _diagnosticConfigRequested = false;
  int savedMode=1000; _savedFlightModeAvailable=loadFlightModeFromNVS(savedMode); _savedFlightModeValue=_savedFlightModeAvailable?savedMode:1000;
  _clientKnown = false;
  _lastTelemetryMs = 0;
  _lastStatusMs = 0;
  setSafeDefaults();

  return apStarted && udpStarted;
}

void DroneWiFiTelemetry::setValueDigitsAndLength(int valueDigits,
                                           int expectedArrayLength) {
  _valueDigits = constrain(valueDigits, 1, 6);
  _expectedArrayLength = constrain(expectedArrayLength, 1, MAX_VALUES);
  _arrayLength = _expectedArrayLength;
  setSafeDefaults();
}

void DroneWiFiTelemetry::setFailsafeTimeout(unsigned long timeoutMs) {
  _failsafeTimeoutMs = timeoutMs;
}

void DroneWiFiTelemetry::setMaxPacketsPerProcess(uint8_t maxPackets) {
  _maxPacketsPerProcess = constrain(maxPackets, static_cast<uint8_t>(1),
                                    static_cast<uint8_t>(8));
}

void DroneWiFiTelemetry::setTelemetryInterval(unsigned long intervalMs) {
  _telemetryIntervalMs = intervalMs;
}

void DroneWiFiTelemetry::setStatusInterval(unsigned long intervalMs) {
  _statusIntervalMs = intervalMs;
}

void DroneWiFiTelemetry::processPackets() {
  char packet[PACKET_BUFFER_SIZE];
  uint8_t processed = 0;

  while (processed < _maxPacketsPerProcess) {
    const int packetSize = _udp.parsePacket();
    if (packetSize <= 0) {
      break;
    }

    const int bytesToRead =
        min(packetSize, static_cast<int>(PACKET_BUFFER_SIZE - 1));
    const int length = _udp.read(packet, bytesToRead);
    processed++;

    if (length <= 0) {
      continue;
    }

    packet[length] = '\0';

    int end = length - 1;
    while (end >= 0 && isspace(static_cast<unsigned char>(packet[end]))) {
      packet[end--] = '\0';
    }

    // Remember first so PIDGET/PING can reply during parsing.
    rememberClient();
    parsePacket(packet);
  }

  applyFailsafeIfNeeded();
}

const int *DroneWiFiTelemetry::getValues() const {
  return _values;
}

int DroneWiFiTelemetry::getArrayLength() const {
  return _arrayLength;
}

unsigned long DroneWiFiTelemetry::getLastPacketAge() const {
  if (_lastControlPacketMs == 0) {
    return 0xFFFFFFFFUL;
  }
  return millis() - _lastControlPacketMs;
}

IPAddress DroneWiFiTelemetry::localIP() const {
  return WiFi.softAPIP();
}

bool DroneWiFiTelemetry::controlValid() const {
  if (_lastControlPacketMs == 0) {
    return false;
  }

  if (_failsafeTimeoutMs == 0) {
    return true;
  }

  return (millis() - _lastControlPacketMs) <= _failsafeTimeoutMs;
}

bool DroneWiFiTelemetry::failsafeActive() const {
  return _failsafeActive;
}

bool DroneWiFiTelemetry::sendTelemetry(float RateRoll,float RatePitch,float RateYaw,float AccX,float AccY,float AccZ,float AngleRoll,float AnglePitch) {
  return sendTelemetry(RateRoll,RatePitch,RateYaw,AccX,AccY,AccZ,AngleRoll,AnglePitch,AngleRoll,AnglePitch);
}

bool DroneWiFiTelemetry::sendTelemetry(float RateRoll,float RatePitch,float RateYaw,float AccX,float AccY,float AccZ,float KalmanRoll,float KalmanPitch,float FlightRoll,float FlightPitch) {
  if(!_clientKnown) return false;
  const unsigned long now=millis();
  if(_telemetryIntervalMs>0&&(now-_lastTelemetryMs)<_telemetryIntervalMs) return false;
  char packet[288];
  const int length=snprintf(packet,sizeof(packet),"TEL,%lu,%.4f,%.4f,%.4f,%.5f,%.5f,%.5f,%.3f,%.3f,%.3f,%.3f",now,RateRoll,RatePitch,RateYaw,AccX,AccY,AccZ,KalmanRoll,KalmanPitch,FlightRoll,FlightPitch);
  if(length<=0||length>=(int)sizeof(packet)||!sendTextPacket(packet)) return false;
  _lastTelemetryMs=now; return true;
}


bool DroneWiFiTelemetry::sendAltitudeTelemetry(uint8_t mode,float baroAltitude,float kalmanAltitude,float verticalVelocity,float accZInertial,float desiredVerticalVelocity,float targetAltitude,float baseThrottle,float inputThrottle,float verticalPIDOutput,bool baroHealthy,bool groundTracking) {
  if(!_clientKnown) return false;
  char packet[320];
  const int length=snprintf(packet,sizeof(packet),"ALT,%lu,%u,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.1f,%.1f,%.2f,%u,%u",millis(),(unsigned)mode,baroAltitude,kalmanAltitude,verticalVelocity,accZInertial,desiredVerticalVelocity,targetAltitude,baseThrottle,inputThrottle,verticalPIDOutput,baroHealthy?1U:0U,groundTracking?1U:0U);
  return length>0&&length<(int)sizeof(packet)&&sendTextPacket(packet);
}

bool DroneWiFiTelemetry::sendControlDiagnostics(uint8_t mode,int chRoll,int chPitch,float desiredAngleRoll,float desiredAnglePitch,float accelAngleRoll,float accelAnglePitch,float kalmanRoll,float kalmanPitch,float flightRoll,float flightPitch,float angleErrorRoll,float angleErrorPitch,float desiredRateRoll,float desiredRatePitch,float rateRoll,float ratePitch,float rateErrorRoll,float rateErrorPitch,float pidOutputRoll,float pidOutputPitch) {
  if(!_clientKnown) return false;
  char packet[320];
  const int length=snprintf(packet,sizeof(packet),"DBG,%lu,%u,%d,%d,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f",millis(),(unsigned int)mode,chRoll,chPitch,desiredAngleRoll,desiredAnglePitch,accelAngleRoll,accelAnglePitch,kalmanRoll,kalmanPitch,flightRoll,flightPitch,angleErrorRoll,angleErrorPitch,desiredRateRoll,desiredRatePitch,rateRoll,ratePitch,rateErrorRoll,rateErrorPitch,pidOutputRoll,pidOutputPitch);
  return length>0&&length<(int)sizeof(packet)&&sendTextPacket(packet);
}

// Full synchronized 20 Hz diagnostic packet used by GUI history/copy tools.
bool DroneWiFiTelemetry::sendFullDiagnostics(const DroneLiveDiagnostics &d) {
  if(!_clientKnown) return false;
  char packet[1152];
  const int length=snprintf(packet,sizeof(packet),
    "DBG3,%lu,%u,%d,%d,%d,%d,%d,%d,%u,%u,%u,%u,%u,%lu,"
    "%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,"
    "%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,"
    "%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,"
    "%.3f,%.3f,%.3f,"
    "%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,"
    "%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,"
    "%.3f,%.3f,%.3f,%.3f,%u,%u,%u,%u,%u,%u,"
    "%d,%d,%d,%d,%.4f,%.4f,%.4f,%lu",
    millis(),(unsigned int)d.mode,d.chRoll,d.chPitch,d.chThrottle,d.chYaw,d.chArm,d.chFlightMode,
    d.armed?1U:0U,d.controlValid?1U:0U,d.failsafe?1U:0U,(unsigned int)d.stopReason,(unsigned int)d.imuFailCount,d.controlAgeMs,
    d.rawAccX,d.rawAccY,d.rawAccZ,d.accX,d.accY,d.accZ,d.accMag,
    d.desiredAngleRoll,d.desiredAnglePitch,d.accelAngleRoll,d.accelAnglePitch,d.kalmanRoll,d.kalmanPitch,d.flightRoll,d.flightPitch,d.angleErrorRoll,d.angleErrorPitch,
    d.desiredRateRoll,d.desiredRatePitch,d.desiredRateYaw,d.rateRoll,d.ratePitch,d.rateYaw,d.rateErrorRoll,d.rateErrorPitch,d.rateErrorYaw,
    d.pidOutputRoll,d.pidOutputPitch,d.pidOutputYaw,
    d.anglePRoll,d.angleIRoll,d.angleDRoll,d.anglePPitch,d.angleIPitch,d.angleDPitch,
    d.ratePRoll,d.rateIRoll,d.rateDRoll,d.ratePPitch,d.rateIPitch,d.rateDPitch,d.ratePYaw,d.rateIYaw,d.rateDYaw,
    d.accelTrustRoll,d.accelTrustPitch,d.effectiveKalmanRRoll,d.effectiveKalmanRPitch,d.accelRejectedRoll?1U:0U,d.accelRejectedPitch?1U:0U,d.rateIEnabled?1U:0U,d.antiWindupActive?1U:0U,d.motorSaturatedLow?1U:0U,d.motorSaturatedHigh?1U:0U,
    d.motor1,d.motor2,d.motor3,d.motor4,d.gyroBiasRoll,d.gyroBiasPitch,d.gyroBiasYaw,d.imuErrorCount);
  return length>0&&length<(int)sizeof(packet)&&sendTextPacket(packet);
}

bool DroneWiFiTelemetry::readDiagnosticConfigRequest() {
  if(!_diagnosticConfigRequested) return false;
  _diagnosticConfigRequested=false;
  return true;
}

bool DroneWiFiTelemetry::sendDiagnosticConfig(const DroneDiagnosticConfig &c) {
  if(!_clientKnown) return false;
  char packet[704];
  const int length=snprintf(packet,sizeof(packet),
    "DCFG2,%u,%u,%u,%lu,%lu,%u,%u,%u,%u,%.5f,%.5f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.1f,%.1f,%.1f,%.1f,%.1f,%.6f,%u,%u,%d,%d,%d,%d,%d,%u,%u,%.3f,%u,%u,%u,%u,%u,%.7f,%.7f",
    (unsigned)c.firmwareMajor,(unsigned)c.firmwareMinor,(unsigned)c.firmwarePatch,(unsigned long)c.loopPeriodUs,(unsigned long)c.imuI2CSpeed,
    (unsigned)c.telemetryIntervalMs,(unsigned)c.statusIntervalMs,(unsigned)c.failsafeTimeoutMs,(unsigned)c.imuFailLimit,
    c.angleStickScale,c.rateStickScale,c.maxAngleRate,c.kalmanProcessNoise,c.kalmanMeasurementNoise,c.kalmanFlightMeasurementNoise,c.kalmanInitialUncertainty,
    c.accTrustFullMagError,c.accTrustRejectMagError,c.accTrustFullInnovation,c.accTrustRejectInnovation,
    c.pidIEnableThrottle,c.rateILimit,c.angleILimit,c.pidOutputLimit,c.throttleMaxUs,c.pwmScale,(unsigned)c.pwmFreq,(unsigned)c.pwmResolution,
    c.motorStopDuty,c.motorIdleDuty,c.motorMaxDuty,c.escMinDuty,c.escMaxDuty,(unsigned)c.accCalSamples,(unsigned)c.levelCalSamples,c.calStillRateLimit,
    (unsigned)c.imuAddress,(unsigned)c.imuCtrl1XL,(unsigned)c.imuCtrl2G,(unsigned)c.imuCtrl6C,(unsigned)c.imuCtrl8XL,c.imuAccSensitivity,c.imuGyroSensitivity);
  return length>0&&length<(int)sizeof(packet)&&sendTextPacket(packet);
}

bool DroneWiFiTelemetry::sendStatus(bool armed,
                                    bool controlValidNow,
                                    bool failsafe,
                                    unsigned long controlAgeMs,
                                    uint8_t imuFailCount,
                                    unsigned long loopOverruns,
                                    uint8_t stopReason,
                                    int throttle,
                                    int motor1,
                                    int motor2,
                                    int motor3,
                                    int motor4) {
  if (!_clientKnown) {
    return false;
  }

  const unsigned long now = millis();
  if (_statusIntervalMs > 0 && (now - _lastStatusMs) < _statusIntervalMs) {
    return false;
  }

  char packet[256];
  const int length = snprintf(
      packet,
      sizeof(packet),
      "STAT,%lu,%u,%u,%u,%lu,%u,%lu,%u,%d,%d,%d,%d,%d",
      now,
      armed ? 1U : 0U,
      controlValidNow ? 1U : 0U,
      failsafe ? 1U : 0U,
      controlAgeMs,
      static_cast<unsigned int>(imuFailCount),
      loopOverruns,
      static_cast<unsigned int>(stopReason),
      throttle,
      motor1,
      motor2,
      motor3,
      motor4);

  if (length <= 0 || length >= static_cast<int>(sizeof(packet))) {
    return false;
  }

  if (!sendTextPacket(packet)) {
    return false;
  }

  _lastStatusMs = now;
  return true;
}

bool DroneWiFiTelemetry::sendEvent(const char *level,
                                   const char *code,
                                   long value) {
  if (!_clientKnown || level == nullptr || code == nullptr) {
    return false;
  }

  // Event level/code are protocol tokens. Reject delimiters that would break
  // the CSV parser on the Python side.
  if (strpbrk(level, ",;\r\n") != nullptr ||
      strpbrk(code, ",;\r\n") != nullptr) {
    return false;
  }

  char packet[160];
  const int length = snprintf(packet,
                              sizeof(packet),
                              "EVT,%lu,%s,%s,%ld",
                              millis(),
                              level,
                              code,
                              value);
  if (length <= 0 || length >= static_cast<int>(sizeof(packet))) {
    return false;
  }
  return sendTextPacket(packet);
}

void DroneWiFiTelemetry::setCurrentPID(const DronePIDValues &pid) {
  if (!validatePID(pid)) {
    return;
  }
  _currentPID = pid;
  _pidInitialized = true;
}

void DroneWiFiTelemetry::setCurrentPID(float PRateRoll,
                                       float PRatePitch,
                                       float PRateYaw,
                                       float IRateRoll,
                                       float IRatePitch,
                                       float IRateYaw,
                                       float DRateRoll,
                                       float DRatePitch,
                                       float DRateYaw,
                                       float PAngleRoll,
                                       float PAnglePitch,
                                       float IAngleRoll,
                                       float IAnglePitch,
                                       float DAngleRoll,
                                       float DAnglePitch) {
  const DronePIDValues pid = {
      PRateRoll, PRatePitch, PRateYaw,
      IRateRoll, IRatePitch, IRateYaw,
      DRateRoll, DRatePitch, DRateYaw,
      PAngleRoll, PAnglePitch,
      IAngleRoll, IAnglePitch,
      DAngleRoll, DAnglePitch};
  setCurrentPID(pid);
}

bool DroneWiFiTelemetry::loadPID(DronePIDValues &pid) {
  setCurrentPID(pid);

  DronePIDValues saved = pid;
  if (!loadPIDFromNVS(saved)) {
    _savedPIDAvailable = false;
    return false;
  }

  pid = saved;
  _currentPID = saved;
  _savedPIDAvailable = true;
  return true;
}

bool DroneWiFiTelemetry::loadPID(float &PRateRoll,
                           float &PRatePitch,
                           float &PRateYaw,
                           float &IRateRoll,
                           float &IRatePitch,
                           float &IRateYaw,
                           float &DRateRoll,
                           float &DRatePitch,
                           float &DRateYaw,
                           float &PAngleRoll,
                           float &PAnglePitch,
                           float &IAngleRoll,
                           float &IAnglePitch,
                           float &DAngleRoll,
                           float &DAnglePitch) {
  DronePIDValues pid = {
      PRateRoll, PRatePitch, PRateYaw,
      IRateRoll, IRatePitch, IRateYaw,
      DRateRoll, DRatePitch, DRateYaw,
      PAngleRoll, PAnglePitch,
      IAngleRoll, IAnglePitch,
      DAngleRoll, DAnglePitch};

  const bool loaded = loadPID(pid);
  copyPIDToReferences(pid,
                      PRateRoll, PRatePitch, PRateYaw,
                      IRateRoll, IRatePitch, IRateYaw,
                      DRateRoll, DRatePitch, DRateYaw,
                      PAngleRoll, PAnglePitch,
                      IAngleRoll, IAnglePitch,
                      DAngleRoll, DAnglePitch);
  return loaded;
}

bool DroneWiFiTelemetry::readPID(DronePIDValues &pid) {
  if (!_newPIDAvailable) {
    return false;
  }

  pid = _pendingPID;
  _newPIDAvailable = false;
  return true;
}

bool DroneWiFiTelemetry::readPID(float &PRateRoll,
                           float &PRatePitch,
                           float &PRateYaw,
                           float &IRateRoll,
                           float &IRatePitch,
                           float &IRateYaw,
                           float &DRateRoll,
                           float &DRatePitch,
                           float &DRateYaw,
                           float &PAngleRoll,
                           float &PAnglePitch,
                           float &IAngleRoll,
                           float &IAnglePitch,
                           float &DAngleRoll,
                           float &DAnglePitch) {
  // Backward-compatible safety: even if loadPID() was accidentally omitted
  // from setup(), the first readPID() call registers the sketch's current
  // PID defaults so PIDGET no longer reports NOT_INITIALIZED.
  if (!_pidInitialized) {
    setCurrentPID(PRateRoll, PRatePitch, PRateYaw,
                  IRateRoll, IRatePitch, IRateYaw,
                  DRateRoll, DRatePitch, DRateYaw,
                  PAngleRoll, PAnglePitch,
                  IAngleRoll, IAnglePitch,
                  DAngleRoll, DAnglePitch);
  }

  DronePIDValues pid;
  if (!readPID(pid)) {
    return false;
  }

  copyPIDToReferences(pid,
                      PRateRoll, PRatePitch, PRateYaw,
                      IRateRoll, IRatePitch, IRateYaw,
                      DRateRoll, DRatePitch, DRateYaw,
                      PAngleRoll, PAnglePitch,
                      IAngleRoll, IAnglePitch,
                      DAngleRoll, DAnglePitch);
  return true;
}

bool DroneWiFiTelemetry::hasNewPID() const {
  return _newPIDAvailable;
}

bool DroneWiFiTelemetry::hasSavedPID() const {
  return _savedPIDAvailable;
}

void DroneWiFiTelemetry::setPIDChangesAllowed(bool allowed) {
  _pidChangesAllowed = allowed;
}

bool DroneWiFiTelemetry::sendCurrentPID() {
  if (!_clientKnown || !_pidInitialized) {
    return false;
  }

  char packet[320];
  const int length = snprintf(
      packet,
      sizeof(packet),
      "PIDVAL,%.6g,%.6g,%.6g,%.6g,%.6g,%.6g,%.6g,%.6g,%.6g,%.6g,%.6g,%.6g,%.6g,%.6g,%.6g",
      _currentPID.PRateRoll,
      _currentPID.PRatePitch,
      _currentPID.PRateYaw,
      _currentPID.IRateRoll,
      _currentPID.IRatePitch,
      _currentPID.IRateYaw,
      _currentPID.DRateRoll,
      _currentPID.DRatePitch,
      _currentPID.DRateYaw,
      _currentPID.PAngleRoll,
      _currentPID.PAnglePitch,
      _currentPID.IAngleRoll,
      _currentPID.IAnglePitch,
      _currentPID.DAngleRoll,
      _currentPID.DAnglePitch);

  if (length <= 0 || length >= static_cast<int>(sizeof(packet))) {
    return false;
  }

  return sendTextPacket(packet);
}

void DroneWiFiTelemetry::setSafeDefaults() {
  for (int i = 0; i < MAX_VALUES; i++) {
    _values[i] = 1500;
  }

  if (_expectedArrayLength > 0) _values[0] = 1500; // Roll
  if (_expectedArrayLength > 1) _values[1] = 1500; // Pitch
  if (_expectedArrayLength > 2) _values[2] = 1000; // Throttle
  if (_expectedArrayLength > 3) _values[3] = 1500; // Yaw
  if (_expectedArrayLength > 4) _values[4] = 1000; // Arm OFF
  if (_expectedArrayLength > 5) _values[5] = validateFlightModeValue(_savedFlightModeValue)?_savedFlightModeValue:1000; // Saved mode, default ANGLE

  _arrayLength = _expectedArrayLength;
}

void DroneWiFiTelemetry::applyFailsafeIfNeeded() {
  if (_failsafeTimeoutMs == 0) {
    _failsafeActive = false;
    return;
  }

  if (_lastControlPacketMs == 0 ||
      (millis() - _lastControlPacketMs) > _failsafeTimeoutMs) {
    setSafeDefaults();
    _failsafeActive = true;
  }
}

void DroneWiFiTelemetry::rememberClient() {
  _clientIP = _udp.remoteIP();
  _clientPort = _udp.remotePort();
  _clientKnown = (_clientPort != 0);
}

bool DroneWiFiTelemetry::parsePacket(char *packet) {
  if (packet == nullptr || packet[0] == '\0') {
    return false;
  }

  if (strcmp(packet, "PING") == 0) {
    return sendTextPacket("PONG");
  }

  if (strcmp(packet, "DIAGGET") == 0) { _diagnosticConfigRequested=true; return true; }

  if (strcmp(packet, "PIDGET") == 0) {
    if (!_pidInitialized) {
      return sendPIDError("NOT_INITIALIZED");
    }
    return sendCurrentPID();
  }

  if (strcmp(packet,"PIDALLGET")==0) {
    if(!_pidInitialized||!_altitudePIDInitialized) return sendPIDError("NOT_INITIALIZED");
    return sendCurrentAllPID();
  }
  if(strncmp(packet,"PIDALLSAVE,",11)==0||strncmp(packet,"PIDALLSAVE;",11)==0||strncmp(packet,"PIDALLSAVE ",11)==0) return parseAllPIDPacket(packet+11,true);
  if(strncmp(packet,"PIDALLSET,",10)==0||strncmp(packet,"PIDALLSET;",10)==0||strncmp(packet,"PIDALLSET ",10)==0) return parseAllPIDPacket(packet+10,false);

  if(strcmp(packet,"MODEGET")==0) return sendSavedFlightMode();
  if(strncmp(packet,"MODESAVE,",9)==0||strncmp(packet,"MODESAVE;",9)==0||strncmp(packet,"MODESAVE ",9)==0) return parseModePacket(packet+9);

  if (strcmp(packet,"ALTPIDGET")==0) {
    if(!_altitudePIDInitialized) return sendAltitudePIDError("NOT_INITIALIZED");
    return sendCurrentAltitudePID();
  }
  if (strncmp(packet,"ALTPIDSAVE,",11)==0 || strncmp(packet,"ALTPIDSAVE;",11)==0 || strncmp(packet,"ALTPIDSAVE ",11)==0) return parseAltitudePIDPacket(packet+11,true);
  if (strncmp(packet,"ALTPIDSET,",10)==0 || strncmp(packet,"ALTPIDSET;",10)==0 || strncmp(packet,"ALTPIDSET ",10)==0) return parseAltitudePIDPacket(packet+10,false);

  if (strncmp(packet, "CAL,", 4) == 0 || strncmp(packet, "CAL;", 4) == 0 || strncmp(packet, "CAL ", 4) == 0) {
    return parseCalibrationPacket(packet + 4);
  }

  if (strcmp(packet, "CALGET") == 0) {
    bool valuesOK=sendCalibrationValues(); bool statusOK=sendCalibrationStatus(); return valuesOK&&statusOK;
  }

  if (strncmp(packet, "ESC,", 4) == 0 || strncmp(packet, "ESC;", 4) == 0 || strncmp(packet, "ESC ", 4) == 0) {
    return parseESCPacket(packet + 4);
  }

  if (strcmp(packet, "ESCGET") == 0) return sendESCStatus();

  if (strncmp(packet, "TRIM,", 5) == 0 || strncmp(packet, "TRIM;", 5) == 0 || strncmp(packet, "TRIM ", 5) == 0) return parseTrimPacket(packet + 5);
  if (strcmp(packet, "TRIMGET") == 0) return sendTrimValues();

  if (strncmp(packet, "PIDSAVE,", 8) == 0 ||
      strncmp(packet, "PIDSAVE;", 8) == 0 ||
      strncmp(packet, "PIDSAVE ", 8) == 0) {
    return parsePIDPacket(packet + 8, true);
  }

  if (strncmp(packet, "PIDSET,", 7) == 0 ||
      strncmp(packet, "PIDSET;", 7) == 0 ||
      strncmp(packet, "PIDSET ", 7) == 0) {
    return parsePIDPacket(packet + 7, false);
  }

  // Backward-compatible runtime PID update.
  if (strncmp(packet, "PID,", 4) == 0 ||
      strncmp(packet, "PID;", 4) == 0 ||
      strncmp(packet, "PID ", 4) == 0) {
    return parsePIDPacket(packet + 4, false);
  }

  if (strncmp(packet, "CTRL,", 5) == 0 ||
      strncmp(packet, "CTRL;", 5) == 0 ||
      strncmp(packet, "CTRL ", 5) == 0) {
    return parseControlPacket(packet + 5);
  }

  // Old control format: six values without CTRL prefix.
  return parseControlPacket(packet);
}

bool DroneWiFiTelemetry::parseControlPacket(char *packet) {
  bool hasSeparator = false;

  for (const char *p = packet; *p != '\0'; p++) {
    if (*p == ',' || *p == ';' ||
        isspace(static_cast<unsigned char>(*p))) {
      hasSeparator = true;
      break;
    }
  }

  if (hasSeparator) {
    return parseDelimitedControl(packet);
  }

  return parseFixedWidthControl(packet);
}

bool DroneWiFiTelemetry::parseDelimitedControl(char *packet) {
  int parsed[MAX_VALUES];
  int count = 0;

  char *savePtr = nullptr;
  char *token = strtok_r(packet, ",; \t\r\n", &savePtr);

  while (token != nullptr && count < _expectedArrayLength) {
    char *endPtr = nullptr;
    const long value = strtol(token, &endPtr, 10);

    if (endPtr == token || *endPtr != '\0') {
      return false;
    }

    parsed[count++] = static_cast<int>(value);
    token = strtok_r(nullptr, ",; \t\r\n", &savePtr);
  }

  if (count != _expectedArrayLength || token != nullptr) {
    return false;
  }

  applyControlValues(parsed, count);
  return true;
}

bool DroneWiFiTelemetry::parseFixedWidthControl(const char *packet) {
  const int requiredLength = _valueDigits * _expectedArrayLength;

  if (static_cast<int>(strlen(packet)) != requiredLength) {
    return false;
  }

  int parsed[MAX_VALUES];

  for (int i = 0; i < _expectedArrayLength; i++) {
    int value = 0;

    for (int j = 0; j < _valueDigits; j++) {
      const char c = packet[i * _valueDigits + j];
      if (!isdigit(static_cast<unsigned char>(c))) {
        return false;
      }
      value = value * 10 + (c - '0');
    }

    parsed[i] = value;
  }

  applyControlValues(parsed, _expectedArrayLength);
  return true;
}

bool DroneWiFiTelemetry::parsePIDPacket(char *packet, bool saveRequested) {
  if (!_pidChangesAllowed) {
    return sendPIDError("LOCKED_ARMED");
  }

  float values[15];
  int count = 0;

  char *savePtr = nullptr;
  char *token = strtok_r(packet, ",; \t\r\n", &savePtr);

  while (token != nullptr && count < 15) {
    char *endPtr = nullptr;
    const float value = strtof(token, &endPtr);

    if (endPtr == token || *endPtr != '\0' || !isfinite(value)) {
      return sendPIDError("INVALID_FORMAT");
    }

    values[count++] = value;
    token = strtok_r(nullptr, ",; \t\r\n", &savePtr);
  }

  if (count != 15 || token != nullptr) {
    return sendPIDError("VALUE_COUNT");
  }

  DronePIDValues pid;
  pid.PRateRoll = values[0];
  pid.PRatePitch = values[1];
  pid.PRateYaw = values[2];
  pid.IRateRoll = values[3];
  pid.IRatePitch = values[4];
  pid.IRateYaw = values[5];
  pid.DRateRoll = values[6];
  pid.DRatePitch = values[7];
  pid.DRateYaw = values[8];
  pid.PAngleRoll = values[9];
  pid.PAnglePitch = values[10];
  pid.IAngleRoll = values[11];
  pid.IAnglePitch = values[12];
  pid.DAngleRoll = values[13];
  pid.DAnglePitch = values[14];

  if (!validatePID(pid)) {
    return sendPIDError("OUT_OF_RANGE");
  }

  if (saveRequested && !savePIDToNVS(pid)) {
    return sendPIDError("SAVE_FAILED");
  }

  _currentPID = pid;
  _pendingPID = pid;
  _pidInitialized = true;
  _newPIDAvailable = true;

  if (saveRequested) {
    _savedPIDAvailable = true;
    sendTextPacket("PIDACK,SAVED");
  } else {
    sendTextPacket("PIDACK,APPLIED");
  }

  sendCurrentPID();
  return true;
}

bool DroneWiFiTelemetry::parseAltitudePIDPacket(char *packet,bool saveRequested) {
  if(!_altitudePIDChangesAllowed) return sendAltitudePIDError("LOCKED_ARMED");
  float v[4]; int count=0; char *savePtr=nullptr; char *token=strtok_r(packet,",; \t\r\n",&savePtr);
  while(token&&count<4) { char *end=nullptr; float x=strtof(token,&end); if(end==token||*end!='\0'||!isfinite(x)) return sendAltitudePIDError("INVALID_FORMAT"); v[count++]=x; token=strtok_r(nullptr,",; \t\r\n",&savePtr); }
  if(count!=4||token) return sendAltitudePIDError("VALUE_COUNT");
  DroneAltitudePIDValues pid{v[0],v[1],v[2],v[3]};
  if(!validateAltitudePID(pid)) return sendAltitudePIDError("OUT_OF_RANGE");
  if(saveRequested&&!saveAltitudePIDToNVS(pid)) return sendAltitudePIDError("SAVE_FAILED");
  _currentAltitudePID=_pendingAltitudePID=pid; _altitudePIDInitialized=true; _newAltitudePIDAvailable=true; if(saveRequested) _savedAltitudePIDAvailable=true;
  sendTextPacket(saveRequested?"ALTPIDACK,SAVED":"ALTPIDACK,APPLIED"); sendCurrentAltitudePID(); return true;
}

void DroneWiFiTelemetry::setCurrentAltitudePID(const DroneAltitudePIDValues &pid) { if(validateAltitudePID(pid)) { _currentAltitudePID=pid; _altitudePIDInitialized=true; } }
bool DroneWiFiTelemetry::loadAltitudePID(DroneAltitudePIDValues &pid) { setCurrentAltitudePID(pid); DroneAltitudePIDValues saved; bool loaded=loadAltitudePIDFromNVS(saved); if(loaded) { pid=saved; setCurrentAltitudePID(saved); _savedAltitudePIDAvailable=true; } return loaded; }
bool DroneWiFiTelemetry::readAltitudePID(DroneAltitudePIDValues &pid) { if(!_newAltitudePIDAvailable) return false; pid=_pendingAltitudePID; _newAltitudePIDAvailable=false; return true; }
void DroneWiFiTelemetry::setAltitudePIDChangesAllowed(bool allowed) { _altitudePIDChangesAllowed=allowed; }
bool DroneWiFiTelemetry::sendCurrentAltitudePID() {
  if(!_clientKnown||!_altitudePIDInitialized) return false;
  char packet[160];
  int n=snprintf(packet,sizeof(packet),"ALTPIDVAL,%.6g,%.6g,%.6g,%.6g",_currentAltitudePID.PVelocityVertical,_currentAltitudePID.IVelocityVertical,_currentAltitudePID.DVelocityVertical,_currentAltitudePID.PAltitude);
  return n>0&&n<(int)sizeof(packet)&&sendTextPacket(packet);
}
bool DroneWiFiTelemetry::validateAltitudePID(const DroneAltitudePIDValues &p) const { return isfinite(p.PVelocityVertical)&&p.PVelocityVertical>=0&&p.PVelocityVertical<=50&&isfinite(p.IVelocityVertical)&&p.IVelocityVertical>=0&&p.IVelocityVertical<=100&&isfinite(p.DVelocityVertical)&&p.DVelocityVertical>=0&&p.DVelocityVertical<=20&&isfinite(p.PAltitude)&&p.PAltitude>=0&&p.PAltitude<=10; }
bool DroneWiFiTelemetry::saveAltitudePIDToNVS(const DroneAltitudePIDValues &p) {
  Preferences x; if(!x.begin(ALT_PID_NAMESPACE,false)) return false; bool ok=true; ok&=x.putUChar("ver",ALT_PID_STORAGE_VERSION)==sizeof(uint8_t); ok&=x.putFloat("pvv",p.PVelocityVertical)==sizeof(float); ok&=x.putFloat("ivv",p.IVelocityVertical)==sizeof(float); ok&=x.putFloat("dvv",p.DVelocityVertical)==sizeof(float); ok&=x.putFloat("pa",p.PAltitude)==sizeof(float); x.end(); return ok;
}
bool DroneWiFiTelemetry::loadAltitudePIDFromNVS(DroneAltitudePIDValues &p) {
  Preferences x; if(!x.begin(ALT_PID_NAMESPACE,true)) return false; if(x.getUChar("ver",0)!=ALT_PID_STORAGE_VERSION) { x.end(); return false; } DroneAltitudePIDValues v{x.getFloat("pvv",NAN),x.getFloat("ivv",NAN),x.getFloat("dvv",NAN),x.getFloat("pa",NAN)}; x.end(); if(!validateAltitudePID(v)) return false; p=v; return true;
}
bool DroneWiFiTelemetry::sendAltitudePIDError(const char *reason) { char packet[80]; int n=snprintf(packet,sizeof(packet),"ALTPIDERR,%s",reason); return n>0&&n<(int)sizeof(packet)&&sendTextPacket(packet); }

bool DroneWiFiTelemetry::sendCurrentAllPID() {
  if(!_clientKnown||!_pidInitialized||!_altitudePIDInitialized) return false;
  char packet[384];
  int n=snprintf(packet,sizeof(packet),
    "PIDALLVAL,%.6g,%.6g,%.6g,%.6g,%.6g,%.6g,%.6g,%.6g,%.6g,%.6g,%.6g,%.6g,%.6g,%.6g,%.6g,%.6g,%.6g,%.6g,%.6g",
    _currentPID.PRateRoll,_currentPID.PRatePitch,_currentPID.PRateYaw,_currentPID.IRateRoll,_currentPID.IRatePitch,_currentPID.IRateYaw,_currentPID.DRateRoll,_currentPID.DRatePitch,_currentPID.DRateYaw,
    _currentPID.PAngleRoll,_currentPID.PAnglePitch,_currentPID.IAngleRoll,_currentPID.IAnglePitch,_currentPID.DAngleRoll,_currentPID.DAnglePitch,
    _currentAltitudePID.PVelocityVertical,_currentAltitudePID.IVelocityVertical,_currentAltitudePID.DVelocityVertical,_currentAltitudePID.PAltitude);
  return n>0&&n<(int)sizeof(packet)&&sendTextPacket(packet);
}

bool DroneWiFiTelemetry::parseAllPIDPacket(char *packet,bool saveRequested) {
  if(!_pidChangesAllowed||!_altitudePIDChangesAllowed) return sendPIDError("LOCKED_ARMED");
  float v[19]; int count=0; char *savePtr=nullptr; char *token=strtok_r(packet,",; \t\r\n",&savePtr);
  while(token&&count<19) { char *end=nullptr; float x=strtof(token,&end); if(end==token||*end!='\0'||!isfinite(x)) return sendPIDError("INVALID_FORMAT"); v[count++]=x; token=strtok_r(nullptr,",; \t\r\n",&savePtr); }
  if(count!=19||token) return sendPIDError("VALUE_COUNT");
  DronePIDValues p{v[0],v[1],v[2],v[3],v[4],v[5],v[6],v[7],v[8],v[9],v[10],v[11],v[12],v[13],v[14]};
  DroneAltitudePIDValues a{v[15],v[16],v[17],v[18]};
  if(!validatePID(p)||!validateAltitudePID(a)) return sendPIDError("OUT_OF_RANGE");
  if(saveRequested) { if(!savePIDToNVS(p)||!saveAltitudePIDToNVS(a)) return sendPIDError("SAVE_FAILED"); _savedPIDAvailable=_savedAltitudePIDAvailable=true; }
  _currentPID=_pendingPID=p; _currentAltitudePID=_pendingAltitudePID=a; _pidInitialized=_altitudePIDInitialized=true; _newPIDAvailable=_newAltitudePIDAvailable=true;
  sendTextPacket(saveRequested?"PIDALLACK,SAVED":"PIDALLACK,APPLIED"); sendCurrentAllPID(); return true;
}

bool DroneWiFiTelemetry::validateFlightModeValue(int modeValue) const { return modeValue==1000||modeValue==1333||modeValue==1667||modeValue==2000; }

bool DroneWiFiTelemetry::saveFlightModeToNVS(int modeValue) {
  if(!validateFlightModeValue(modeValue)) return false;
  Preferences p;
  if(!p.begin(MODE_NAMESPACE,false)) return false;
  bool ok=p.putUChar("ver",MODE_STORAGE_VERSION)==sizeof(uint8_t)&&p.putInt("mode",modeValue)==sizeof(int32_t); p.end(); return ok;
}

bool DroneWiFiTelemetry::loadFlightModeFromNVS(int &modeValue) {
  Preferences p; if(!p.begin(MODE_NAMESPACE,true)) return false; if(p.getUChar("ver",0)!=MODE_STORAGE_VERSION) { p.end(); return false; } int v=p.getInt("mode",1000); p.end(); if(!validateFlightModeValue(v)) return false; modeValue=v; return true;
}

bool DroneWiFiTelemetry::saveFlightMode(int modeValue) {
  if(!validateFlightModeValue(modeValue)||!saveFlightModeToNVS(modeValue)) return false;
  _savedFlightModeValue=modeValue;
  _savedFlightModeAvailable=true;
  return true;
}

bool DroneWiFiTelemetry::loadFlightMode(int &modeValue) {
  int v=1000; if(!loadFlightModeFromNVS(v)) { modeValue=1000; _savedFlightModeValue=1000; _savedFlightModeAvailable=false; return false; } modeValue=v; _savedFlightModeValue=v; _savedFlightModeAvailable=true; return true;
}

bool DroneWiFiTelemetry::sendSavedFlightMode() {
  if(!_clientKnown) return false;
  char packet[48];
  int n=snprintf(packet,sizeof(packet),"MODEVAL,%d",validateFlightModeValue(_savedFlightModeValue)?_savedFlightModeValue:1000);
  return n>0&&n<(int)sizeof(packet)&&sendTextPacket(packet);
}

bool DroneWiFiTelemetry::sendModeError(const char *reason) { char packet[64]; int n=snprintf(packet,sizeof(packet),"MODEERR,%s",reason); return n>0&&n<(int)sizeof(packet)&&sendTextPacket(packet); }

bool DroneWiFiTelemetry::parseModePacket(char *packet) {
  if(!_pidChangesAllowed) return sendModeError("LOCKED_ARMED");
  char *end=nullptr;
  long value=strtol(packet,&end,10);
  if(end==packet||*end!='\0') return sendModeError("INVALID_FORMAT");
  if(!validateFlightModeValue((int)value)) return sendModeError("OUT_OF_RANGE");
  if(!saveFlightMode((int)value)) return sendModeError("SAVE_FAILED");
  sendTextPacket("MODEACK,SAVED");
  return sendSavedFlightMode();
}

void DroneWiFiTelemetry::applyControlValues(const int *parsed, int count) {
  if (parsed == nullptr || count != _expectedArrayLength) {
    return;
  }

  for (int i = 0; i < count; i++) {
    _values[i] = constrain(parsed[i], 1000, 2000);
  }

  _arrayLength = count;
  _lastControlPacketMs = millis();
  _failsafeActive = false;
}

bool DroneWiFiTelemetry::validatePID(const DronePIDValues &pid) const {
  const float proportional[] = {
      pid.PRateRoll, pid.PRatePitch, pid.PRateYaw,
      pid.PAngleRoll, pid.PAnglePitch};
  const float integral[] = {
      pid.IRateRoll, pid.IRatePitch, pid.IRateYaw,
      pid.IAngleRoll, pid.IAnglePitch};
  const float derivative[] = {
      pid.DRateRoll, pid.DRatePitch, pid.DRateYaw,
      pid.DAngleRoll, pid.DAnglePitch};

  for (float value : proportional) {
    if (!isfinite(value) || value < 0.0f || value > 100.0f) return false;
  }
  for (float value : integral) {
    if (!isfinite(value) || value < 0.0f || value > 500.0f) return false;
  }
  for (float value : derivative) {
    if (!isfinite(value) || value < 0.0f || value > 20.0f) return false;
  }

  return true;
}

bool DroneWiFiTelemetry::savePIDToNVS(const DronePIDValues &pid) {
  Preferences preferences;
  if (!preferences.begin(PID_NAMESPACE, false)) {
    return false;
  }

  bool ok = true;
  ok &= preferences.putUChar("ver", PID_STORAGE_VERSION) == sizeof(uint8_t);
  ok &= preferences.putFloat("prr", pid.PRateRoll) == sizeof(float);
  ok &= preferences.putFloat("prp", pid.PRatePitch) == sizeof(float);
  ok &= preferences.putFloat("pry", pid.PRateYaw) == sizeof(float);
  ok &= preferences.putFloat("irr", pid.IRateRoll) == sizeof(float);
  ok &= preferences.putFloat("irp", pid.IRatePitch) == sizeof(float);
  ok &= preferences.putFloat("iry", pid.IRateYaw) == sizeof(float);
  ok &= preferences.putFloat("drr", pid.DRateRoll) == sizeof(float);
  ok &= preferences.putFloat("drp", pid.DRatePitch) == sizeof(float);
  ok &= preferences.putFloat("dry", pid.DRateYaw) == sizeof(float);
  ok &= preferences.putFloat("par", pid.PAngleRoll) == sizeof(float);
  ok &= preferences.putFloat("pap", pid.PAnglePitch) == sizeof(float);
  ok &= preferences.putFloat("iar", pid.IAngleRoll) == sizeof(float);
  ok &= preferences.putFloat("iap", pid.IAnglePitch) == sizeof(float);
  ok &= preferences.putFloat("dar", pid.DAngleRoll) == sizeof(float);
  ok &= preferences.putFloat("dap", pid.DAnglePitch) == sizeof(float);

  preferences.end();
  return ok;
}

bool DroneWiFiTelemetry::loadPIDFromNVS(DronePIDValues &pid) {
  Preferences preferences;
  if (!preferences.begin(PID_NAMESPACE, true)) {
    return false;
  }

  if (preferences.getUChar("ver", 0) != PID_STORAGE_VERSION) {
    preferences.end();
    return false;
  }

  DronePIDValues loaded;
  loaded.PRateRoll = preferences.getFloat("prr", NAN);
  loaded.PRatePitch = preferences.getFloat("prp", NAN);
  loaded.PRateYaw = preferences.getFloat("pry", NAN);
  loaded.IRateRoll = preferences.getFloat("irr", NAN);
  loaded.IRatePitch = preferences.getFloat("irp", NAN);
  loaded.IRateYaw = preferences.getFloat("iry", NAN);
  loaded.DRateRoll = preferences.getFloat("drr", NAN);
  loaded.DRatePitch = preferences.getFloat("drp", NAN);
  loaded.DRateYaw = preferences.getFloat("dry", NAN);
  loaded.PAngleRoll = preferences.getFloat("par", NAN);
  loaded.PAnglePitch = preferences.getFloat("pap", NAN);
  loaded.IAngleRoll = preferences.getFloat("iar", NAN);
  loaded.IAnglePitch = preferences.getFloat("iap", NAN);
  loaded.DAngleRoll = preferences.getFloat("dar", NAN);
  loaded.DAnglePitch = preferences.getFloat("dap", NAN);

  preferences.end();

  if (!validatePID(loaded)) {
    return false;
  }

  pid = loaded;
  return true;
}

void DroneWiFiTelemetry::copyPIDToReferences(const DronePIDValues &pid,
                                       float &PRateRoll,
                                       float &PRatePitch,
                                       float &PRateYaw,
                                       float &IRateRoll,
                                       float &IRatePitch,
                                       float &IRateYaw,
                                       float &DRateRoll,
                                       float &DRatePitch,
                                       float &DRateYaw,
                                       float &PAngleRoll,
                                       float &PAnglePitch,
                                       float &IAngleRoll,
                                       float &IAnglePitch,
                                       float &DAngleRoll,
                                       float &DAnglePitch) const {
  PRateRoll = pid.PRateRoll;
  PRatePitch = pid.PRatePitch;
  PRateYaw = pid.PRateYaw;
  IRateRoll = pid.IRateRoll;
  IRatePitch = pid.IRatePitch;
  IRateYaw = pid.IRateYaw;
  DRateRoll = pid.DRateRoll;
  DRatePitch = pid.DRatePitch;
  DRateYaw = pid.DRateYaw;
  PAngleRoll = pid.PAngleRoll;
  PAnglePitch = pid.PAnglePitch;
  IAngleRoll = pid.IAngleRoll;
  IAnglePitch = pid.IAnglePitch;
  DAngleRoll = pid.DAngleRoll;
  DAnglePitch = pid.DAnglePitch;
}

bool DroneWiFiTelemetry::sendTextPacket(const char *packet) {
  if (!_clientKnown || packet == nullptr) {
    return false;
  }

  if (_udp.beginPacket(_clientIP, _clientPort) != 1) {
    return false;
  }

  _udp.write(reinterpret_cast<const uint8_t *>(packet), strlen(packet));
  return (_udp.endPacket() == 1);
}

bool DroneWiFiTelemetry::sendPIDError(const char *reason) {
  char packet[64];
  const int length = snprintf(packet, sizeof(packet), "PIDERR,%s", reason);
  if (length <= 0 || length >= static_cast<int>(sizeof(packet))) {
    return false;
  }
  return sendTextPacket(packet);
}

// ============================================================
// CALIBRATION PROTOCOL / NVS
// ============================================================

void DroneWiFiTelemetry::setCalibrationChangesAllowed(bool allowed) { _calibrationChangesAllowed=allowed; }

bool DroneWiFiTelemetry::readCalibrationCommand(DroneCalibrationCommand &command) {
  if(!_newCalibrationCommand) return false;
  command=_pendingCalibrationCommand; _pendingCalibrationCommand=DroneCalibrationCommand{}; _newCalibrationCommand=false; return true;
}

void DroneWiFiTelemetry::setCurrentCalibration(const DroneCalibrationValues &values) {
  if(!validateCalibration(values)) return;
  _currentCalibration=values; _calibrationInitialized=true;
}

bool DroneWiFiTelemetry::loadCalibration(DroneCalibrationValues &values) {
  DroneCalibrationValues loaded;
  if(!loadCalibrationFromNVS(loaded)) { _savedCalibrationAvailable=false; setCurrentCalibration(values); return false; }
  values=loaded; _currentCalibration=loaded; _calibrationInitialized=true; _savedCalibrationAvailable=true; return true;
}

bool DroneWiFiTelemetry::saveCalibration(const DroneCalibrationValues &values) {
  if(!validateCalibration(values)||!saveCalibrationToNVS(values)) return false;
  _currentCalibration=values; _calibrationInitialized=true; _savedCalibrationAvailable=true; return true;
}

bool DroneWiFiTelemetry::resetCalibrationStorage() {
  DroneCalibrationValues defaults;
  if(!saveCalibrationToNVS(defaults)) return false;
  _currentCalibration=defaults; _calibrationInitialized=true; _savedCalibrationAvailable=true; return true;
}

bool DroneWiFiTelemetry::sendCalibrationValues() {
  if(!_clientKnown) return false;
  if(!_calibrationInitialized) { _currentCalibration=DroneCalibrationValues{}; _calibrationInitialized=true; }
  char packet[256];
  int length=snprintf(packet,sizeof(packet),"CALVAL,%.7g,%.7g,%.7g,%.7g,%.7g,%.7g,%.7g,%.7g",
    _currentCalibration.accelOffsetX,_currentCalibration.accelOffsetY,_currentCalibration.accelOffsetZ,
    _currentCalibration.accelScaleX,_currentCalibration.accelScaleY,_currentCalibration.accelScaleZ,
    _currentCalibration.levelTrimRoll,_currentCalibration.levelTrimPitch);
  return length>0&&length<(int)sizeof(packet)&&sendTextPacket(packet);
}

bool DroneWiFiTelemetry::sendCalibrationStatus() {
  if(!_clientKnown) return false;
  if(!_calibrationInitialized) { _currentCalibration=DroneCalibrationValues{}; _calibrationInitialized=true; }
  char packet[80];
  int length=snprintf(packet,sizeof(packet),"CALSTAT,%u,%u,%u",_currentCalibration.accelCalibrated?1U:0U,_currentCalibration.levelCalibrated?1U:0U,_savedCalibrationAvailable?1U:0U);
  return length>0&&length<(int)sizeof(packet)&&sendTextPacket(packet);
}

bool DroneWiFiTelemetry::sendCalibrationAck(const char *action,const char *detail) {
  if(!action||!detail||strpbrk(action,",;\r\n")||strpbrk(detail,",;\r\n")) return false;
  char packet[96]; int length=snprintf(packet,sizeof(packet),"CALACK,%s,%s",action,detail);
  return length>0&&length<(int)sizeof(packet)&&sendTextPacket(packet);
}

bool DroneWiFiTelemetry::sendCalibrationProgress(const char *position,uint8_t completed,uint8_t total,const char *detail) {
  if(!position||!detail||strpbrk(position,",;\r\n")||strpbrk(detail,",;\r\n")) return false;
  char packet[112]; int length=snprintf(packet,sizeof(packet),"CALPROG,ACC,%s,%u,%u,%s",position,(unsigned)completed,(unsigned)total,detail);
  return length>0&&length<(int)sizeof(packet)&&sendTextPacket(packet);
}

bool DroneWiFiTelemetry::sendCalibrationError(const char *action,const char *reason) {
  if(!action||!reason||strpbrk(action,",;\r\n")||strpbrk(reason,",;\r\n")) return false;
  char packet[112]; int length=snprintf(packet,sizeof(packet),"CALERR,%s,%s",action,reason);
  return length>0&&length<(int)sizeof(packet)&&sendTextPacket(packet);
}

const char *DroneWiFiTelemetry::accelPositionName(DroneAccelPosition position) {
  switch(position) {
    case ACC_POS_LEVEL:return "LEVEL"; case ACC_POS_RIGHT:return "RIGHT"; case ACC_POS_LEFT:return "LEFT";
    case ACC_POS_NOSE_DOWN:return "NOSE_DOWN"; case ACC_POS_NOSE_UP:return "NOSE_UP"; case ACC_POS_UPSIDE_DOWN:return "UPSIDE_DOWN";
    default:return "NONE";
  }
}

DroneAccelPosition DroneWiFiTelemetry::parseAccelPosition(const char *token) {
  if(!token) return ACC_POS_NONE;
  if(strcmp(token,"LEVEL")==0) return ACC_POS_LEVEL;
  if(strcmp(token,"RIGHT")==0) return ACC_POS_RIGHT;
  if(strcmp(token,"LEFT")==0) return ACC_POS_LEFT;
  if(strcmp(token,"NOSE_DOWN")==0) return ACC_POS_NOSE_DOWN;
  if(strcmp(token,"NOSE_UP")==0) return ACC_POS_NOSE_UP;
  if(strcmp(token,"UPSIDE_DOWN")==0) return ACC_POS_UPSIDE_DOWN;
  return ACC_POS_NONE;
}

bool DroneWiFiTelemetry::parseCalibrationPacket(char *packet) {
  if(!packet||!packet[0]) return sendCalibrationError("CAL","INVALID_FORMAT");
  char *savePtr=nullptr; char *action=strtok_r(packet,",; \t\r\n",&savePtr); if(!action) return sendCalibrationError("CAL","INVALID_FORMAT");
  for(char *p=action;*p;p++) *p=(char)toupper((unsigned char)*p);

  if(strcmp(action,"GET")==0) { bool valuesOK=sendCalibrationValues(); bool statusOK=sendCalibrationStatus(); return valuesOK&&statusOK; }
  if(!_calibrationChangesAllowed) return sendCalibrationError(action,"LOCKED_SAFETY");
  if(_newCalibrationCommand) return sendCalibrationError(action,"BUSY");

  DroneCalibrationCommand command;
  if(strcmp(action,"IMU_TEST")==0) command.type=CAL_CMD_IMU_TEST;
  else if(strcmp(action,"GYRO")==0) command.type=CAL_CMD_GYRO;
  else if(strcmp(action,"LEVEL")==0) command.type=CAL_CMD_LEVEL;
  else if(strcmp(action,"RESET")==0) command.type=CAL_CMD_RESET;
  else if(strcmp(action,"ACC")==0) {
    char *sub=strtok_r(nullptr,",; \t\r\n",&savePtr); if(!sub) return sendCalibrationError("ACC","INVALID_FORMAT");
    for(char *p=sub;*p;p++) *p=(char)toupper((unsigned char)*p);
    if(strcmp(sub,"START")==0) command.type=CAL_CMD_ACC_START;
    else if(strcmp(sub,"CANCEL")==0) command.type=CAL_CMD_ACC_CANCEL;
    else if(strcmp(sub,"CAPTURE")==0) {
      char *pos=strtok_r(nullptr,",; \t\r\n",&savePtr); if(!pos) return sendCalibrationError("ACC","POSITION_REQUIRED");
      for(char *p=pos;*p;p++) *p=(char)toupper((unsigned char)*p);
      command.type=CAL_CMD_ACC_CAPTURE; command.position=parseAccelPosition(pos); if(command.position==ACC_POS_NONE) return sendCalibrationError("ACC","INVALID_POSITION");
    } else return sendCalibrationError("ACC","UNKNOWN_COMMAND");
  } else if(strcmp(action,"OFFSET")==0||strcmp(action,"ACC_OFFSET")==0) {
    float values[3]={0.0f,0.0f,0.0f};
    for(uint8_t i=0;i<3;i++) {
      char *token=strtok_r(nullptr,",; \t\r\n",&savePtr); if(!token) return sendCalibrationError("OFFSET","VALUE_COUNT");
      char *endPtr=nullptr; values[i]=strtof(token,&endPtr); if(endPtr==token||*endPtr!='\0'||!isfinite(values[i])||values[i]<-0.5f||values[i]>0.5f) return sendCalibrationError("OFFSET","OUT_OF_RANGE");
    }
    command.type=CAL_CMD_ACC_OFFSET_SAVE; command.valueX=values[0]; command.valueY=values[1]; command.valueZ=values[2];
  } else return sendCalibrationError(action,"UNKNOWN_COMMAND");

  if(strtok_r(nullptr,",; \t\r\n",&savePtr)!=nullptr) return sendCalibrationError(action,"EXTRA_VALUES");
  _pendingCalibrationCommand=command; _newCalibrationCommand=true; return true;
}

bool DroneWiFiTelemetry::validateCalibration(const DroneCalibrationValues &v) const {
  const float offsets[]={v.accelOffsetX,v.accelOffsetY,v.accelOffsetZ}; const float scales[]={v.accelScaleX,v.accelScaleY,v.accelScaleZ}; const float trims[]={v.levelTrimRoll,v.levelTrimPitch};
  for(float x:offsets) if(!isfinite(x)||x<-0.5f||x>0.5f) return false;
  for(float x:scales) if(!isfinite(x)||x<0.5f||x>1.5f) return false;
  for(float x:trims) if(!isfinite(x)||x<-15.0f||x>15.0f) return false;
  return true;
}

bool DroneWiFiTelemetry::saveCalibrationToNVS(const DroneCalibrationValues &v) {
  if(!validateCalibration(v)) return false;
  Preferences preferences; if(!preferences.begin(CAL_NAMESPACE,false)) return false; bool ok=true;
  ok&=preferences.putUChar("ver",CAL_STORAGE_VERSION)==sizeof(uint8_t);
  ok&=preferences.putFloat("aox",v.accelOffsetX)==sizeof(float); ok&=preferences.putFloat("aoy",v.accelOffsetY)==sizeof(float); ok&=preferences.putFloat("aoz",v.accelOffsetZ)==sizeof(float);
  ok&=preferences.putFloat("asx",v.accelScaleX)==sizeof(float); ok&=preferences.putFloat("asy",v.accelScaleY)==sizeof(float); ok&=preferences.putFloat("asz",v.accelScaleZ)==sizeof(float);
  ok&=preferences.putFloat("ltr",v.levelTrimRoll)==sizeof(float); ok&=preferences.putFloat("ltp",v.levelTrimPitch)==sizeof(float);
  ok&=preferences.putBool("acv",v.accelCalibrated)==sizeof(bool); ok&=preferences.putBool("lcv",v.levelCalibrated)==sizeof(bool);
  preferences.end(); return ok;
}

bool DroneWiFiTelemetry::loadCalibrationFromNVS(DroneCalibrationValues &v) {
  Preferences preferences; if(!preferences.begin(CAL_NAMESPACE,true)) return false;
  uint8_t version=preferences.getUChar("ver",0); if(version!=1&&version!=CAL_STORAGE_VERSION) { preferences.end(); return false; }
  DroneCalibrationValues x;
  x.accelOffsetX=preferences.getFloat("aox",NAN); x.accelOffsetY=preferences.getFloat("aoy",NAN); x.accelOffsetZ=preferences.getFloat("aoz",NAN);
  x.accelScaleX=preferences.getFloat("asx",NAN); x.accelScaleY=preferences.getFloat("asy",NAN); x.accelScaleZ=preferences.getFloat("asz",NAN);
  x.levelTrimRoll=preferences.getFloat("ltr",NAN); x.levelTrimPitch=preferences.getFloat("ltp",NAN);
  if(version>=2) { x.accelCalibrated=preferences.getBool("acv",false); x.levelCalibrated=preferences.getBool("lcv",false); }
  else { x.accelCalibrated=true; x.levelCalibrated=true; }
  preferences.end(); if(!validateCalibration(x)) return false; v=x; return true;
}



// ============================================================
// ESC CALIBRATION SCHEDULER / NVS
// ============================================================

void DroneWiFiTelemetry::setESCChangesAllowed(bool allowed) { _escChangesAllowed=allowed; }

bool DroneWiFiTelemetry::readESCCommand(DroneESCCommand &command) {
  if(!_newESCCommand) return false;
  command=_pendingESCCommand; _pendingESCCommand=DroneESCCommand{}; _newESCCommand=false; return true;
}

bool DroneWiFiTelemetry::loadESCCalibrationState() {
  if(_escStateLoaded) return true;
  return loadESCStateFromNVS();
}

bool DroneWiFiTelemetry::scheduleESCCalibration() {
  if(!_escStateLoaded) loadESCStateFromNVS();
  _escCalibrationScheduled=true; _escLastResult=ESC_RESULT_SCHEDULED; _escStateLoaded=true;
  return saveESCStateToNVS();
}

bool DroneWiFiTelemetry::cancelESCCalibration() {
  if(!_escStateLoaded) loadESCStateFromNVS();
  _escCalibrationScheduled=false; _escLastResult=ESC_RESULT_CANCELLED; _escStateLoaded=true;
  return saveESCStateToNVS();
}

bool DroneWiFiTelemetry::consumeScheduledESCCalibration() {
  if(!_escStateLoaded&&!loadESCStateFromNVS()) return false;
  if(!_escCalibrationScheduled) return false;
  // Clear BEFORE producing any high PWM. If power/reset is interrupted during
  // calibration, the next boot stays safe and the user must explicitly schedule again.
  _escCalibrationScheduled=false; _escLastResult=ESC_RESULT_NONE;
  return saveESCStateToNVS();
}

bool DroneWiFiTelemetry::markESCCalibrationCompleted() {
  _escCalibrationScheduled=false; _escLastResult=ESC_RESULT_COMPLETED; _escStateLoaded=true;
  return saveESCStateToNVS();
}

bool DroneWiFiTelemetry::sendESCStatus() {
  if(!_clientKnown) return false;
  if(!_escStateLoaded) loadESCStateFromNVS();
  char packet[64]; int length=snprintf(packet,sizeof(packet),"ESCSTAT,%u,%u",_escCalibrationScheduled?1U:0U,(unsigned)_escLastResult);
  return length>0&&length<(int)sizeof(packet)&&sendTextPacket(packet);
}

bool DroneWiFiTelemetry::sendESCAck(const char *action,const char *detail) {
  if(!action||!detail||strpbrk(action,",;\r\n")||strpbrk(detail,",;\r\n")) return false;
  char packet[96]; int length=snprintf(packet,sizeof(packet),"ESCACK,%s,%s",action,detail);
  return length>0&&length<(int)sizeof(packet)&&sendTextPacket(packet);
}

bool DroneWiFiTelemetry::sendESCProgress(const char *phase,uint8_t percent) {
  if(!phase||strpbrk(phase,",;\r\n")) return false;
  char packet[80]; int length=snprintf(packet,sizeof(packet),"ESCPROG,%s,%u",phase,(unsigned)percent);
  return length>0&&length<(int)sizeof(packet)&&sendTextPacket(packet);
}

bool DroneWiFiTelemetry::sendESCError(const char *action,const char *reason) {
  if(!action||!reason||strpbrk(action,",;\r\n")||strpbrk(reason,",;\r\n")) return false;
  char packet[96]; int length=snprintf(packet,sizeof(packet),"ESCERR,%s,%s",action,reason);
  return length>0&&length<(int)sizeof(packet)&&sendTextPacket(packet);
}

bool DroneWiFiTelemetry::parseESCPacket(char *packet) {
  if(!packet||!packet[0]) return sendESCError("ESC","INVALID_FORMAT");
  char *savePtr=nullptr; char *action=strtok_r(packet,",; \t\r\n",&savePtr); if(!action) return sendESCError("ESC","INVALID_FORMAT");
  for(char *p=action;*p;p++) *p=(char)toupper((unsigned char)*p);

  if(strcmp(action,"GET")==0) return sendESCStatus();
  if(!_escChangesAllowed) return sendESCError(action,"LOCKED_SAFETY");
  if(_newESCCommand) return sendESCError(action,"BUSY");

  DroneESCCommand command;
  if(strcmp(action,"SCHEDULE")==0) command.type=ESC_CMD_SCHEDULE;
  else if(strcmp(action,"CANCEL")==0) command.type=ESC_CMD_CANCEL;
  else return sendESCError(action,"UNKNOWN_COMMAND");

  if(strtok_r(nullptr,",; \t\r\n",&savePtr)!=nullptr) return sendESCError(action,"EXTRA_VALUES");
  _pendingESCCommand=command; _newESCCommand=true; return true;
}

bool DroneWiFiTelemetry::saveESCStateToNVS() {
  Preferences preferences; if(!preferences.begin(ESC_NAMESPACE,false)) return false; bool ok=true;
  ok&=preferences.putUChar("ver",ESC_STORAGE_VERSION)==sizeof(uint8_t);
  ok&=preferences.putBool("pending",_escCalibrationScheduled)==sizeof(bool);
  ok&=preferences.putUChar("result",(uint8_t)_escLastResult)==sizeof(uint8_t);
  preferences.end(); return ok;
}

bool DroneWiFiTelemetry::loadESCStateFromNVS() {
  Preferences preferences; if(!preferences.begin(ESC_NAMESPACE,true)) { _escStateLoaded=true; _escCalibrationScheduled=false; _escLastResult=ESC_RESULT_NONE; return false; }
  uint8_t version=preferences.getUChar("ver",0);
  if(version!=ESC_STORAGE_VERSION) { preferences.end(); _escStateLoaded=true; _escCalibrationScheduled=false; _escLastResult=ESC_RESULT_NONE; return false; }
  _escCalibrationScheduled=preferences.getBool("pending",false);
  uint8_t result=preferences.getUChar("result",0); _escLastResult=result<=ESC_RESULT_CANCELLED?(DroneESCResult)result:ESC_RESULT_NONE;
  preferences.end(); _escStateLoaded=true; return true;
}

// ============================================================
// FLIGHT TRIM PROTOCOL / NVS
// ============================================================

bool DroneWiFiTelemetry::readTrimCommand(DroneTrimCommand &command) {
  if(!_newTrimCommand) return false;
  command=_pendingTrimCommand; _pendingTrimCommand=DroneTrimCommand{}; _newTrimCommand=false; return true;
}

void DroneWiFiTelemetry::setCurrentTrim(const DroneFlightTrimValues &values) {
  if(!validateTrim(values)) return;
  _currentTrim=values; _trimInitialized=true;
}

bool DroneWiFiTelemetry::loadFlightTrim(DroneFlightTrimValues &values) {
  DroneFlightTrimValues loaded;
  if(!loadTrimFromNVS(loaded)) { _savedTrimAvailable=false; values.saved=false; setCurrentTrim(values); return false; }
  loaded.saved=true; values=loaded; _currentTrim=loaded; _trimInitialized=true; _savedTrimAvailable=true; return true;
}

bool DroneWiFiTelemetry::saveFlightTrim(const DroneFlightTrimValues &values) {
  DroneFlightTrimValues saved=values; saved.saved=true;
  if(!validateTrim(saved)||!saveTrimToNVS(saved)) return false;
  _currentTrim=saved; _trimInitialized=true; _savedTrimAvailable=true; return true;
}

bool DroneWiFiTelemetry::resetFlightTrimStorage() {
  DroneFlightTrimValues zero; zero.saved=true;
  if(!saveTrimToNVS(zero)) return false;
  _currentTrim=zero; _trimInitialized=true; _savedTrimAvailable=true; return true;
}

bool DroneWiFiTelemetry::sendTrimValues() {
  if(!_clientKnown) return false;
  if(!_trimInitialized) { _currentTrim=DroneFlightTrimValues{}; _trimInitialized=true; }
  char packet[96]; int length=snprintf(packet,sizeof(packet),"TRIMVAL,%.6g,%.6g,%u",_currentTrim.roll,_currentTrim.pitch,_currentTrim.saved?1U:0U);
  return length>0&&length<(int)sizeof(packet)&&sendTextPacket(packet);
}

bool DroneWiFiTelemetry::sendTrimAck(const char *action,const char *detail) {
  if(!action||!detail||strpbrk(action,",;\r\n")||strpbrk(detail,",;\r\n")) return false;
  char packet[80]; int length=snprintf(packet,sizeof(packet),"TRIMACK,%s,%s",action,detail);
  return length>0&&length<(int)sizeof(packet)&&sendTextPacket(packet);
}

bool DroneWiFiTelemetry::sendTrimError(const char *action,const char *reason) {
  if(!action||!reason||strpbrk(action,",;\r\n")||strpbrk(reason,",;\r\n")) return false;
  char packet[96]; int length=snprintf(packet,sizeof(packet),"TRIMERR,%s,%s",action,reason);
  return length>0&&length<(int)sizeof(packet)&&sendTextPacket(packet);
}

bool DroneWiFiTelemetry::parseTrimPacket(char *packet) {
  if(!packet||!packet[0]) return sendTrimError("TRIM","INVALID_FORMAT");
  char *savePtr=nullptr; char *action=strtok_r(packet,",; \t\r\n",&savePtr); if(!action) return sendTrimError("TRIM","INVALID_FORMAT");
  for(char *p=action;*p;p++) *p=(char)toupper((unsigned char)*p);

  if(strcmp(action,"GET")==0) return sendTrimValues();
  if(_newTrimCommand) return sendTrimError(action,"BUSY");

  DroneTrimCommand command;
  if(strcmp(action,"RESET")==0) command.type=TRIM_CMD_RESET;
  else if(strcmp(action,"APPLY")==0||strcmp(action,"SAVE")==0) {
    float values[2]={0.0f,0.0f};
    for(uint8_t i=0;i<2;i++) {
      char *token=strtok_r(nullptr,",; \t\r\n",&savePtr); if(!token) return sendTrimError(action,"VALUE_COUNT");
      char *endPtr=nullptr; values[i]=strtof(token,&endPtr); if(endPtr==token||*endPtr!='\0'||!isfinite(values[i])||values[i]<-5.0f||values[i]>5.0f) return sendTrimError(action,"OUT_OF_RANGE");
    }
    command.type=strcmp(action,"SAVE")==0?TRIM_CMD_SAVE:TRIM_CMD_APPLY; command.roll=values[0]; command.pitch=values[1];
  } else return sendTrimError(action,"UNKNOWN_COMMAND");

  if(strtok_r(nullptr,",; \t\r\n",&savePtr)!=nullptr) return sendTrimError(action,"EXTRA_VALUES");
  _pendingTrimCommand=command; _newTrimCommand=true; return true;
}

bool DroneWiFiTelemetry::validateTrim(const DroneFlightTrimValues &values) const {
  return isfinite(values.roll)&&isfinite(values.pitch)&&values.roll>=-5.0f&&values.roll<=5.0f&&values.pitch>=-5.0f&&values.pitch<=5.0f;
}

bool DroneWiFiTelemetry::saveTrimToNVS(const DroneFlightTrimValues &values) {
  if(!validateTrim(values)) return false;
  Preferences preferences; if(!preferences.begin(TRIM_NAMESPACE,false)) return false; bool ok=true;
  ok&=preferences.putUChar("ver",TRIM_STORAGE_VERSION)==sizeof(uint8_t);
  ok&=preferences.putFloat("roll",values.roll)==sizeof(float); ok&=preferences.putFloat("pitch",values.pitch)==sizeof(float);
  preferences.end(); return ok;
}

bool DroneWiFiTelemetry::loadTrimFromNVS(DroneFlightTrimValues &values) {
  Preferences preferences; if(!preferences.begin(TRIM_NAMESPACE,true)) return false;
  if(preferences.getUChar("ver",0)!=TRIM_STORAGE_VERSION) { preferences.end(); return false; }
  DroneFlightTrimValues loaded; loaded.roll=preferences.getFloat("roll",NAN); loaded.pitch=preferences.getFloat("pitch",NAN); loaded.saved=true;
  preferences.end(); if(!validateTrim(loaded)) return false; values=loaded; return true;
}
