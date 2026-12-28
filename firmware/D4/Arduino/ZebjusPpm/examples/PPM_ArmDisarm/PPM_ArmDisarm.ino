#include <ZebjusPpm.h>

ZebjusPpmControl Receiver;
ZebjusPpmControl::Config config;

// All settings can be customized here before begin().
const int PPM_PIN = D10;
const uint8_t CHANNEL_COUNT = 0; // Auto: 4-8; use 6 for exact six, 8 for exact eight
const uint32_t ARM_TIME = 5000;          // ms
const uint32_t DISARM_TIME = 1000;       // ms
const uint32_t AUTO_DISARM_TIME = 15000; // ms, 0 disables
const uint32_t SIGNAL_TIMEOUT = 100;    // ms
const uint32_t LOOP_TIMEOUT = 100;      // ms
const uint16_t THROTTLE_LOW = 1050;
const uint16_t YAW_RIGHT = 1900;
const uint16_t YAW_LEFT = 1100;
const uint16_t THROTTLE_MOVEMENT = 20;

const bool ReverseCH[8] = {
  false, false, false, false, false, false, false, false
}; // CH1 through CH8; verify throttle/yaw direction on the bench

void setup() {
  Serial.begin(115200);
  config.pin = PPM_PIN;
  config.expectedChannels = CHANNEL_COUNT;
  config.edge = RISING;
  config.rollChannel = 1;
  config.pitchChannel = 2;
  config.throttleChannel = 3;
  config.yawChannel = 4;
  config.flightModeChannel = 5; // 0 disables; low = ANGLE, high = RATE
  config.requireFlightMode = false;
  config.pulseMin = 900;
  config.pulseCenter = 1500;
  config.pulseMax = 2100;
  config.modeLow = 1400;
  config.modeHigh = 1600;
  config.yawNeutralBand = 100;
  config.armHoldMs = ARM_TIME;
  config.disarmHoldMs = DISARM_TIME;
  config.autoDisarmMs = AUTO_DISARM_TIME;
  config.signalTimeoutMs = SIGNAL_TIMEOUT;
  config.updateTimeoutMs = LOOP_TIMEOUT;
  config.throttleLow = THROTTLE_LOW;
  config.yawRight = YAW_RIGHT;
  config.yawLeft = YAW_LEFT;
  config.throttleMovement = THROTTLE_MOVEMENT;
  for (int i = 0; i < 8; ++i) config.reverse[i] = ReverseCH[i];

  if (!Receiver.begin(config)) {
    Serial.println("PPM_INIT_FAILED");
    while (true) delay(100);
  }
}

void loop() {
  // Bench demonstration ONLY: this does not drive any motor.
  // A flight controller must pass real external safety checks to update()
  // and stop outputs immediately if signalValid or armed is false.
  const auto& rc = Receiver.update();

  // rc.armed, rc.signalValid, rc.channels[0..7], rc.raw[0..7] are available.
  // Receiver.roll(), .pitch(), .throttle(), .yaw() use the configured mapping.

  static uint32_t lastPrint = 0;
  if (uint32_t(millis() - lastPrint) < 200) return;
  lastPrint = millis();

  for (uint8_t ch = 1; ch <= 8; ++ch) {
    Serial.print("CH");
    Serial.print(ch);
    Serial.print('=');
    Serial.print(Receiver.read(ch));
    Serial.print(' ');
  }
  Serial.print(" | Signal=");
  Serial.print(rc.signalValid ? "OK" : "LOST");
  Serial.print(" | Armed=");
  Serial.print(rc.armed ? "YES" : "NO");
  Serial.print(" | Ready=");
  Serial.print(rc.armReady ? "YES" : "NO");
  Serial.print(" | Status=");
  Serial.print(Receiver.statusText());
  Serial.print(" | Reason=");
  Serial.print(Receiver.reasonText());
  Serial.print(" | Mode=");
  Serial.print(Receiver.flightModeText());
  Serial.print(" | Arm_ms=");
  Serial.print(rc.armElapsedMs);
  Serial.print(" | Disarm_ms=");
  Serial.print(rc.disarmElapsedMs);
  Serial.print(" | Idle_ms=");
  Serial.println(rc.idleElapsedMs);
}
