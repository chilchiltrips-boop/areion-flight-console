# DroneWiFiTelemetry v3.1.0

ESP32 Wi-Fi UDP control/telemetry library for ZEBJUS flight-controller v3.1.0.

Preserved: six-channel control, failsafe, Angle/Rate PID compatibility, calibration, flight trim, ESC scheduling, status/events and diagnostics.

Added/updated:
- `ALT` vertical-estimator/controller telemetry.
- Unified PID protocol: `PIDALLGET`, `PIDALLVAL`, `PIDALLSET`, `PIDALLSAVE`, `PIDALLACK`.
- `PIDALL` carries 19 values: Rate 9 + Angle 6 + Vertical Velocity 3 + Altitude P 1.
- Saved flight-mode protocol: `MODEGET`, `MODEVAL`, `MODESAVE`, `MODEACK`, `MODEERR`.
- Saved mode NVS default is ANGLE=1000; valid values are 1000, 1333, 1667 and 2000.

Legacy `PID*` and `ALTPID*` messages remain implemented only for compatibility with older clients. v3.1.0 GUI uses the unified `PIDALL` workflow.
