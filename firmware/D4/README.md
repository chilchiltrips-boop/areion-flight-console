# AREION F450 D4 · firmware & Python

This edition preserves the tested D4 F450 flight controller and the original angle/rate PID equations, Kalman filter, yaw sign, motor mixing, PWM frequency/resolution and fixed pins. No web code runs the stabilizer. Angle mode implements the angle-to-rate cascade; Rate mode bypasses the angle PID; the existing 0.3 s blend transitions between them. The main controller targets 4000 µs / 250 Hz; actual timing must be measured on the board.

## Install

1. The existing uploaded 4.0.0 firmware works with the D4 console for setup, normal arming and settings. Install 4.0.1 only if the local USB-confirmed ESC calibration option is needed (or for a fresh build).
2. Copy the two folders in `Arduino/` (ZebjusPpm 1.1.1 and DroneWiFiTelemetry 4.0.1) into the Arduino sketchbook libraries folder. Remove conflicting older copies.
3. Open `Arduino/DroneWiFiTelemetry/examples/F450_Areion/F450_Areion.ino`. Copy `AreionD4Secrets.h.example` to `AreionD4Secrets.h` in the same folder. Choose a private, unique edit key (or reuse the key on your own existing device). Do not commit this private header. Never share the key in a public repo.
4. Select XIAO ESP32C6 and ESP32 Arduino core 3.x. Disconnect motor power and remove propellers before uploading. The sketch uses the fixed D0-D3 PWM pins, D10 PPM and board-default I2C D4/D5.
5. Connect to aerion_drone (initial Wi-Fi password 12345678; change it with the existing Serial WIFI commands). Use the private EDIT_KEY for actual settings updates. For Python, install the local package in Python/ using pip install -e . from that directory, or run console.py from that directory. Version 4 protocol is unchanged.

## Defaults

Rate Roll/Pitch P=1, I=5, D=.019; Rate Yaw P=1, I=5, D=0. Angle Roll/Pitch P=2, I=0, D=0. Acc offsets additive X=-.04, Y=.02, Z=.17 g. Gyro calibration uses 2000 stationary samples and recomputes biases each startup. Stick scales .15, blend .3 s; PPM default, channel 5, low<1400 Angle / high>1600 Rate; 5 s arm, 1 s disarm, 15 s idle auto-disarm, 100 ms timeout. Existing settings already stored in NVS take precedence over defaults; use the WebApp preset and save if desired.

## ESC calibration (4.0.1)

The WebApp schedules one request for the next startup. A normal reboot never issues the high endpoint. A schedule is consumed in NVS before the endpoint routine, and is not repeated on subsequent restarts. The default private-header setting `AREION_ESC_CONFIRM_PIN=-2` uses a local USB Serial Monitor confirmation at 115200, no added GPIO. At the next boot, the FC waits for a new exact line `ESC CONFIRM` within 30 seconds, or `ESC CANCEL` to abort. Firmware keeps the same 3 s high and 3 s low routine only after confirmation. **Remove propellers** before the calibration procedure; verify the ESC manufacturer's calibration instructions and safe power wiring. Motor power and USB supply must not be incorrectly paralleled. A scheduled boot with no confirmation aborts, even if a power interruption caused the reboot. Set -1 to disable the capability or specify a separately verified dedicated active-low switch pin if required. HELLO's existing capability flag indicates available confirmation, not necessarily a GPIO.

## Validation

The source is based on the previously bench-tested D4 firmware. Host tests exercise mocked I/O, persistence, input arbitration, arming guards, calibration and failsafe. They are not an ESP32 hardware build or a propeller-on flight validation. The D4 browser console should be tested independently with motor power disconnected before any flight. Save commands do not arm; verify actual corrected signals, mode, gyro status, and failsafe.
