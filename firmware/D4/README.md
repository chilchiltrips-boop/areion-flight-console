# AREION F450 D4 · firmware & Python

This edition preserves the tested D4 F450 flight controller and the original angle/rate PID equations, Kalman filter, yaw sign, motor mixing, PWM frequency/resolution and fixed pins. No web code runs the stabilizer. Angle mode implements the angle-to-rate cascade; Rate mode bypasses the angle PID; the existing 0.3 s blend transitions between them. The main controller targets 4000 µs / 250 Hz; actual timing must be measured on the board.

## Firmware 1.0.0 — first upload

1. Install Arduino ESP32 core **3.3.7**; select **XIAO ESP32C6**, default 4 MB OTA partition scheme, USB CDC enabled. Remove propellers, disconnect ESC motor battery and avoid paralleling USB with ESC BEC power.
2. Copy the two folders in `Arduino/` (ZebjusPpm 1.1.1 and DroneWiFiTelemetry 4.1.0) into Arduino's sketchbook libraries folder. Remove conflicting old copies. Open **F450_Areion.ino** from DroneWiFiTelemetry/examples/F450_Areion and Upload. Do not erase NVS if you want to retain existing settings.
3. A separate per-device Wi-Fi edit key is created and stored on first boot; no private header is required. An optional private AreionD4Secrets.h can supply a 16–32 character alphanumeric initial key (ignored after the first saved key). Use USB WebApp **Show Wi-Fi key**, or Serial Monitor at 115200 with `KEY SHOW` while disarmed after gyro calibration. Keep it private. Wi-Fi defaults: aerion_drone / 12345678; change credentials via `WIFI HELP`, `WIFI NAME ...`, `WIFI PASS ...`, `WIFI SAVE`, restart. Only one AP station allowed.
4. Open [D4 WebApp](https://chilchiltrips-boop.github.io/areion-flight-console/d4.html) online using desktop Chrome/Edge; wait for offline readiness. Close Arduino Serial Monitor. Select USB cable and Connect, or join FC Wi-Fi, select Wi-Fi AP and enter the device key for editing. Allow local network access if prompted. If the browser blocks public-to-local HTTP, use the repository's `python3 scripts/serve-d4.py` localhost fallback.
5. Run the setup wizard: safety, hardware, gyro/acc offsets, input source, transmitter / AP neutral test, ESC, mode and PID, save/readback, restart/verify, then **Finish setup**. An NVS completion marker must be read back before flight arming is enabled. The wizard does not arm. AP RC neutral test requires Wi-Fi (USB configuration/telemetry only). All original flight logic is kept independent of the browser.
6. Python uses the existing D4 wire protocol and UDP port 8080. Install package from Python/ via `pip install -e .` or run console.py. HELLO and LIVE layout unchanged. New INFO identifies firmware version and setup state.

## Future firmware updates — USB only

From the published D4 console, connect USB and ensure FC is disarmed, gyro ready, transmitter and motor battery off, no pending ESC calibration. Download the verified D4 package online or from the offline cache. Click **Update firmware via USB**, confirm, then keep the FC attached. The app checks D4 manifest/hash, flash target and partition table, locks outputs until reboot, writes the inactive application slot, verifies readback and selects that slot. It does not erase configuration/NVS or install A1 firmware. After reboot reconnect and check version/device identity. If USB flash cannot use the default OTA selection, recover with Arduino IDE. No Wi-Fi firmware upload/OTA.

## Defaults

Rate Roll/Pitch P=1, I=5, D=.019; Rate Yaw P=1, I=5, D=0. Angle Roll/Pitch P=2, I=0, D=0. Acc offsets additive X=-.04, Y=.02, Z=.17 g. Gyro calibration uses 2000 stationary samples and recomputes biases each startup. Stick scales .15, blend .3 s; PPM default, channel 5, low<1400 Angle / high>1600 Rate; 5 s arm, 1 s disarm, 15 s idle auto-disarm, 100 ms timeout. Existing settings already stored in NVS take precedence over defaults; use the WebApp preset and save if desired.

## ESC calibration (D4 v1.0.0)

The WebApp schedules one request for the next startup. A normal reboot never issues the high endpoint. A schedule is consumed in NVS before the endpoint routine, and is not repeated on subsequent restarts. The default private-header setting `AREION_ESC_CONFIRM_PIN=-2` uses a local USB Serial Monitor confirmation at 115200, no added GPIO. At the next boot, the FC waits for a new exact line `ESC CONFIRM` within 30 seconds, or `ESC CANCEL` to abort. Firmware keeps the same 3 s high and 3 s low routine only after confirmation. **Remove propellers** before the calibration procedure; verify the ESC manufacturer's calibration instructions and safe power wiring. Motor power and USB supply must not be incorrectly paralleled. A scheduled boot with no confirmation aborts, even if a power interruption caused the reboot. Set -1 to disable the capability or specify a separately verified dedicated active-low switch pin if required. HELLO's existing capability flag indicates available confirmation, not necessarily a GPIO.

## Validation

The source is based on the previously bench-tested D4 firmware. Host tests exercise mocked I/O, persistence, input arbitration, arming guards, calibration and failsafe. They are not an ESP32 hardware build or a propeller-on flight validation. The D4 browser console should be tested independently with motor power disconnected before any flight. Save commands do not arm; verify actual corrected signals, mode, gyro status, and failsafe.
