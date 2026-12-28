# DroneWiFiTelemetry 4.0.1 for F450

Arduino firmware release · D4 protocol · Wi-Fi AP with one station

## Install

1. Use Arduino IDE with Arduino-ESP32 3.x and the board that matches your XIAO. The starting target is ESP32-C6. The ESP32-C3 RMT port is experimental. D10 is resolved by the selected XIAO variant.
2. Back up old copies first. Avoid two installed copies with the same header. Use Sketch → Include Library → Add .ZIP Library for ZebjusPpm_v1.1.1.zip, followed by DroneWiFiTelemetry 4.0.1 library folder.
3. Open File → Examples → DroneWiFiTelemetry → WiFi_Setup for a standalone Wi-Fi test. This sketch never configures motor outputs. It shares the saved Wi-Fi record with F450_Areion.
4. Open File → Examples → DroneWiFiTelemetry → F450_Areion for the full integrated firmware. Keep the original sketch as a backup. The new example is a complete replacement sketch, not an extra Arduino tab.
5. On USB serial boards select the correct USB port and enable USB CDC On Boot when needed. Open Serial Monitor at 115200 baud, with Newline or Both NL & CR. Wait for calibration before editing.
6. Connect to aerion_drone using 12345678 on first use. Change this public example password over USB before enabling remote control. Only one Wi-Fi station may connect. Disconnect the first device before connecting another. The full example serves firmware info at http://192.168.4.1/ and D4 at HTTP POST /v4 and UDP 8080. WiFi_Setup only tests the AP and USB console.

## Serial commands

Send one uppercase command per line. Wi-Fi user name means the AP name (SSID). No separate Wi-Fi account exists.

    WIFI SHOW
    WIFI NAME Aerion_Lab
    WIFI PASS ExampleOnly897
    WIFI SAVE

Wait for the saved-and-verified message. Restart the board manually while disarmed. Reconnect with the new details. Forget the saved network on the phone if it keeps trying an old password. The example password above is for illustration only.

| Command | Effect |
|---|---|
| WIFI HELP | Show usage |
| WIFI SHOW | Active, saved and staged SSIDs. Hides the password |
| WIFI NAME text | Stage SSID. WIFI SSID and WIFI USER are aliases |
| WIFI PASS text | Stage passphrase. WIFI PASSWORD is an alias |
| WIFI CANCEL | Discard unsaved changes |
| WIFI RESET | Stage the initial Wi-Fi credentials only |
| WIFI SAVE | Store both values in one NVS record, verify, and apply at the next boot |

Use printable ASCII. SSID length 1–32, password length 8–63. Internal spaces are allowed. Omit surrounding quotes and leading or trailing spaces. To recover defaults over USB, send WIFI RESET and WIFI SAVE on separate lines, then restart. This does not reset PID or receiver settings. Saving is blocked while armed or calibrating. No wireless command edits the AP credentials. NVS is read at startup. An invalid saved record disables the AP pending USB recovery. The firmware never echoes a password. Your Serial Monitor may retain local command history.

## Firmware behavior

- The default is PPM, 8 channels on D10. The AP stays available for configuration and telemetry. PPM works without an app. In AP mode the chosen client must provide fresh control frames. No automatic switching to a different input source occurs.
- The original Kalman, cascaded Angle and Rate PID, yaw sign, motor mixing, D0–D3 order, 250 Hz PWM and 12-bit resolution are retained. The FC aims for 4 ms. Serial, network and NVS operations are outside the flight loop. Actual timing and RF coexistence require physical measurement.
- Changes include shared RC policy, configuration loading, checked I2C reads, gyro stillness checks, disabled outputs on detected sensor failure, checked PWM setup, and throttle cut at or below the saved low threshold. PPM initialization failure leaves Wi-Fi diagnostics available if other startup checks pass. The stick, PID, RX and offset defaults are supplied by src/DwtFields.inc, then overridden by valid stored groups. Changing just the initial variables in the sketch does not override these groups.
- The integrated example starts Wi-Fi via Telemetry.begin(config,EDIT_KEY,ESC_CONFIRM_PIN,escCalibration). It calls receiveWiFiData, reads state, uses allowOutputs, and publishes sendWiFiData. Keep the epoch and calibration interlocks if adapting it. The legacy class still has its original protocol. For a v3 sketch using the old class, call wifiConsole(Serial, armed) regularly if needed and use its default constructor for the new Wi-Fi defaults.
- The example reads a separate EDIT_KEY from AreionD4Secrets.h (copy the .example file and choose a private value). Change this per kit and keep it private. It authorizes future D4 clients. Use any long random printable ASCII token without spaces or commas. USB Wi-Fi changes do not change this key. UDP and HTTP use plain text on the local AP. Do not expose these services externally.
- Matching WebApp and Python clients are included in the D4 edition of the Areion repository. extras/PROTOCOL.md and extras/schema.json are the integration contract. Existing v3 settings do not automatically migrate into the v4 namespace.

## Bench limits

Remove propellers and isolate motor power before configuring. First confirm Wi-Fi settings survive reboot, a second station cannot join, CH1–8 direction and CH5 mode are correct, the gyro is healthy and the signal-loss state disarms. Check loop jitter and independent cutoff before allowing any motor operation. With the existing failsafe, loss of RC commands cuts motor drive and can cause a fall. This is bench firmware. No autonomous recovery or landing is provided.

ESC calibration stays disabled on ordinary boot. With ESC_CONFIRM_PIN=-2, a one-shot schedule requires a new exact USB serial line ESC CONFIRM at 115200 within 30 seconds of next startup; ESC CANCEL or time expiry aborts. Set -1 to disable scheduling entirely or choose a verified dedicated active-low pin for switch confirmation. The existing endpoint routine commands high output: remove propellers and follow the ESC instructions. Never call it unconditionally from setup.

Host checks cover C++ logic with mocked peripherals, serial persistence, firmware packet handling and failure cases. No real Arduino board build, USB session, Wi-Fi association, flight timing or motor test is claimed.
