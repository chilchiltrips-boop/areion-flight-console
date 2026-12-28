# ZebjusPpm v1.1.1

This release also enables the RMT source on ESP32-C3 as an experimental target. Test with PPM_Read first. No hardware validation is claimed.

ZEBJUS LLP's PPM-SUM input library for XIAO ESP32-C6 / Arduino-ESP32 3.x (RMT hardware receiver).
The original raw receiver implementation and existing PulsePosition-style API are retained.
The optional ZebjusPpmControl class adds eight-channel RC policy and status; it does not drive motors.

## Installation and wiring

Arduino IDE > Sketch > Include Library > Add .ZIP Library. Install this archive.
Remove an older manually installed copy if the IDE reports multiple libraries.
Select your XIAO ESP32-C6 or XIAO ESP32-C3. Open File > Examples > ZebjusPpm > PPM_Read or PPM_ArmDisarm.
Set Serial Monitor to 115200 baud.
PPM signal: D10 as defined by the selected XIAO board; use common GND and a 3.3 V-compatible signal.
Before using a receiver with a higher signal voltage, provide appropriate level conversion.
The receiver must output PPM-SUM, not PWM, iBUS or SBUS.

## Examples

- PPM_Read: original simple raw receiver example, automatically reads up to 8 channels.
- PPM_ArmDisarm: adjustable channel mapping, reverse and arming policy with serial status.
  No IMU, PID, ESC, PWM or motor code is included.

## Simple control API

```cpp
#include <ZebjusPpm.h>
ZebjusPpmControl receiver;
ZebjusPpmControl::Config config;

void setup() {
  Serial.begin(115200);
  config.pin = D10;
  config.expectedChannels = 0; // auto 4..8; set 6 or 8 for fixed count
  config.reverse[1] = true;   // reverse CH2 (example only)
  config.armHoldMs = 5000;
  config.disarmHoldMs = 1000;
  config.autoDisarmMs = 15000;
  if (!receiver.begin(config)) {
    Serial.println("PPM_INIT_FAILED");
    while (true) delay(100);
  }
}

void loop() {
  const auto& rc = receiver.update(); // bench test only
  // rc.channels[0..7], rc.raw[0..7], rc.signalValid, rc.armed
}
```

The default mapping is CH1 roll, CH2 pitch, CH3 throttle, CH4 yaw, CH5 flight mode.
CH6-CH8 are auxiliary inputs. Raw values are microsecond pulse widths.
Reverse is applied before evaluating throttle, yaw and mode. Verify all directions,
especially throttle and yaw, with propellers removed. Do not enable reversal blindly.
Missing or invalid channels return 0 (invalid sentinel, not a safe ESC command).
When auto-detecting, a change in channel count disarms the controller.
For production, set the expected count to the actual receiver output count.
Mode status is optional and not a flight controller itself.

### Configurable variables

| Config field | Default | Meaning |
|---|---|---|
| pin | D10 on the selected XIAO | PPM GPIO |
| edge | RISING | RISING or FALLING edge |
| syncIdleUs | 3000 | PPM synchronization idle |
| expectedChannels | 0 | Auto 4..8; 4..8 exact count |
| rollChannel, pitchChannel, throttleChannel, yawChannel | 1, 2, 3, 4 | 1-based channel mapping, unique |
| flightModeChannel | 5 | 0 disables, else separate channel |
| reverse[8] | false for all | CH1..CH8 reverse (0-based indices) |
| pulseMin, pulseCenter, pulseMax | 900, 1500, 2100 | Valid range and reversal center (us) |
| throttleLow | 1050 | Low throttle threshold (us) |
| yawLeft, yawRight | 1100, 1900 | Disarm/arm threshold (us) |
| yawNeutralBand | 100 | Centered yaw tolerance +/- us |
| modeLow, modeHigh | 1400, 1600 | CH5 below low = ANGLE; above high = RATE; intermediate retains last mode |
| requireFlightMode | false | Optional require known mode before arm |
| armHoldMs | 5000 | Continuous low throttle + right yaw, 100..60000 ms |
| disarmHoldMs | 1000 | Continuous low throttle + left yaw, 100..60000 ms |
| autoDisarmMs | 15000 | Low-throttle inactivity timeout; 0 disables |
| throttleMovement | 20 | Throttle movement threshold resetting inactivity (us) |
| signalTimeoutMs | 100 | Valid-frame timeout, 50..2000 ms |
| updateTimeoutMs | 100 | Maximum control-loop update gap, 20..2000 ms |

Settings are applied at begin(). To change them, stop the aircraft and call end()/begin();
begin() itself disarms and resets. There is no NVS or live armed reconfiguration.

### Status and safety behavior

1. Starts disarmed. A new valid frame must show low throttle and centered yaw before a right-yaw arm gesture can begin.
2. Low throttle + continuous right yaw for the configured arm hold time arms. Releasing the gesture, raising throttle or losing signal resets the pending gesture.
3. Low throttle + continuous left yaw for the configured disarm hold time disarms. Raising throttle interrupts this gesture.
4. Auto-disarm is based on inactivity at low throttle, not simply time since arming. Movement reaching throttleMovement restarts the timer. High throttle prevents inactivity disarm.
5. Missing/stale/invalid PPM frames, a channel-count change or an excessive gap between update() calls disarm; stale/invalid inputs are cleared. After recovery, a fresh centered-low-throttle frame and a new right-yaw hold are needed. A held right-yaw stick does not auto-rearm.
6. An explicit false passed to update(false) inhibits arming and disarms immediately. Keep passing false for as long as external safety checks fail.
7. forceDisarm() disarms immediately; a new normal arm gesture is possible later when permitted.
8. PPM itself cannot identify RF loss if the receiver continues transmitting valid preset/held channel values. Configure and bench-test the receiver's own failsafe. Do not rely solely on this library.

Call update() at every control loop iteration (e.g. 250 Hz). If the application freezes,
the library cannot asynchronously stop ESCs; it detects a loop gap on the next call.
Never use stale state or wait for a print interval before handling motor output.
In an actual flight controller, pass real external safety/IMU/kill-switch checks
as the armAllowed argument and explicitly command safe motor stop whenever
!rc.signalValid || !rc.armed or any external check fails. Include an independent
hardware/ESC watchdog as appropriate. No automatic motor control is provided.
A fully healthy signal does not mean the aircraft is safe to fly.

### Accessors

- update(armAllowed = true): returns a reference to the current state; call each loop.
- state(): most recently updated state (does not refresh hardware).
- isArmed(), isSignalValid(), channelCount()
- read(1..8): corrected channel; raw(1..8): uncorrected channel.
- roll(), pitch(), throttle(), yaw(): corrected values after channel mapping.
- State fields: raw[8], channels[8], channelCount, signalValid, armed, armReady,
  armElapsedMs, disarmElapsedMs, idleElapsedMs, signalAgeMs, status, reason, flightMode.
- statusText(), reasonText(), flightModeText(): diagnostic labels.
- diagnostics(): original low-level atomic RMT snapshot, including counts and age.
- forceDisarm(), end(): explicit disarm / stop input.

Status labels include NOT_STARTED, DISARMED, ARM_HOLD, ARMED, DISARM_HOLD,
SIGNAL_LOST, INHIBITED, UPDATE_TIMEOUT and INIT_FAILED.
Reasons include STARTUP, ARM_GESTURE, DISARM_GESTURE, SIGNAL_LOST,
AUTO_DISARM, MANUAL, INHIBITED, UPDATE_TIMEOUT and INIT_FAILED.
Arm/disarm progress fields reset at state transitions. A fault remains disarmed
on recovery; status becomes DISARMED on the next valid new frame.

## Validation

The hardware-independent RC policy tests in extras/tests/test_rc_state.cpp can be
run with a desktop C++11 compiler:

```sh
g++ -std=c++11 -Wall -Wextra -Werror -I src extras/tests/test_rc_state.cpp src/ZebjusRcState.cpp -o rc_test
./rc_test
```

Tests cover arm/disarm holds, interrupted gestures, startup and recovery
interlocks, high throttle, inactivity auto-disarm, throttle motion, reversed
channels, six/eight channel counts, signal/loop timeouts, manual/external
disarm, invalid configuration, duplicate frames, flight mode and clock rollover.
Desktop host tests do not prove ESP32-C6 hardware compatibility, RMT timing or
flight safety. Actual Arduino board compilation and bench tests are still required.

## License

MIT. Copyright (c) 2026 ZEBJUS LLP. Original notice retained.
