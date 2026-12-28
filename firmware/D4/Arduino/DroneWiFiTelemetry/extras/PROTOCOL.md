# DroneWiFiTelemetry 4.0.1 · D4 client contract

The integrated F450_Areion sketch is the authority. The AP always stays on when available. One device can connect. One editor session may issue writes. A browser and Python on that device may both read. Serial credential editing is separate.

## Transport

- UDP request and reply at 192.168.4.1 port 8080. Replies go to the calling socket.
- HTTP GET / returns firmware identification. HTTP POST http://192.168.4.1/v4 accepts one plain ASCII packet per request with X-DWT header value 4 and Content-Type text/plain. Replies are text/plain. The same D4 encoding is used over UDP.
- For a future local WebApp use http://localhost:5173 or http://127.0.0.1:5173. Port 8080 also works for those origins. OPTIONS preflight is implemented. The browser may require local network permission. file URLs and arbitrary online origins are excluded. No UI is hosted by this firmware.
- One packet per request. No spaces, CR, LF, empty fields or quotes. Uppercase operations. Use ASCII decimal numbers with a dot. Maximum request size 511 bytes. Reserve at least 1024 bytes for a reply. Malformed packets can yield no reply. Local trusted AP only. HELLO, GET and LIVE are unauthenticated.
- Defaults are control at 50 Hz (every 20 ms) and LIVE polling at 10–20 Hz. Read settings at connection or after an edit. Send one SAVE per group on explicit user action. The FC loop targets 250 Hz independently. Polling and KEEP do not refresh the RC stream. Benchmark timing on actual hardware. These rates are targets.

## Packet grammar

    D4,id,HELLO
    D4,id,GET,group
    D4,id,LIVE
    D4,id,CLAIM,boot,clientNonce,editKey
    D4,id,KEEP,token,seq,stamp
    D4,id,RC,token,rcSeq,stamp,ch1,ch2,ch3,ch4,ch5,ch6,ch7,ch8
    D4,id,SAVE,token,seq,stamp,group,expectedRevision,value1,...,valueN
    D4,id,ACT,token,seq,stamp,action[,argument]
    D4,id,RELEASE,token,seq,stamp

Every reply begins with D4,id,boot,fcMillis, then one of the following payloads.

    OK,HELLO,4,settingsGeneration,escPinEnabled
    OK,GROUP,group,revision,value1,...,valueN
    OK,LIVE,value1,...,value50
    OK,OWNER,token
    OK,KEPT
    OK,RC
    OK,SAVED,group,revision,value1,...,valueN
    OK,result
    OK,RELEASED
    ERR,reason

Use a unique nonzero uint32 request id. Boot changes invalidate prior sessions and cached settings. Obtain boot from HELLO. The client chooses a fresh nonzero uint32 nonce. The edit key is in the integrated sketch and is separate from the Wi-Fi password. A session expires after 3000 ms without successful writes. An idle editor should send KEEP about once per second. RELEASE is blocked while armed on AP. Use separate strictly increasing uint32 sequence counters for RC and for all other writes. Begin at 1 for a new token. Do not reuse an old session after a restart.

stamp is estimated FC time at command creation in uint32 milliseconds. Estimate the offset using fcMillis minus midpoint of local monotonic send and receive times. Refresh from low-latency replies. Frames older than or equal to apTimeoutMs and other writes aged 500 ms or more are rejected. Maximum future skew is 20 ms. Never resend a stale stick value. On a dropped settings response read the group before retrying. The last identical non-RC write can replay its acknowledgement.

## Semantics

1. GET the group and keep revision. Edit a local copy. SAVE transmits the complete group in the order below. Check OK,SAVED and GET again. Require matching revision and float32 equivalent values. No partial updates. STALE_REVISION requires reload. Commands can also fail with BUSY, ACCESS, SESSION, LOCKED, RANGE, STORAGE, SAVE_UNCERTAIN, STALE_TIME, STALE_SEQUENCE or PPM_SELECTED. Never display success after a timeout or failed readback.
2. A disarmed save writes a single group record to NVS and checks readback. Unchanged existing data does not require another flash write. A successful settings commit bumps the current boot's settingsGeneration. LIVE appliedRevision shows the generation consumed by the flight loop. Group revisions persist independently. After a save start fresh input. Armed state, stick positions, weights and gyro biases are never automatically restored.
3. SOURCE value 1 selects AP and 2 selects PPM. Save it only while disarmed. RC requires AP, exactly eight integers from 1000 through 2000, in order roll, pitch, throttle, yaw, AUX1–4. Reversal affects both paths. Source selection and mode are separate messages. Extra slots never become stick pulses. PPM uses CH5 by default, below 1400 for Angle, above 1600 for Rate, retaining the last known mode between them.
4. SAVE MODE sets the AP startup mode while disarmed in AP mode. ACT MODE,1 selects Angle or ACT MODE,2 selects Rate in RAM only, also usable during AP control. Reply OK,MODE. The actual packet uses commas between all fields. GET MODE returns the saved mode. LIVE shows current mode and blend.
5. ACT ARM returns OK,ARM_WINDOW only with fresh AP, calibrated IMU, low throttle and centered roll, pitch and yaw. An authorization window lasting armHoldMs + 4000 ms still requires the normal yaw gesture. ACT DISARM clears AP input, returning OK,DISARM_REQUESTED. Verify the actual armed state through LIVE. Never infer it from ACK alone. PPM uses local stick gestures. Lost input disarms with no automatic fallback.
6. ACT GYRO starts a disarmed calibration. OK,GYRO_REQUESTED confirms the request. Monitor gyroState, gyroSamples and three bias outputs through LIVE. Each boot recalibrates. ACCEL offsets are additive in g. MODE is AP only. AngleWeight is computed by the FC. AngleMode is reported by the FC. Set the transition duration through STICK.
7. ACT ESC_SCHEDULE and ACT ESC_CANCEL request or cancel one boot only. Possible acknowledgements are OK,SCHEDULED and OK,CANCELLED. 4.0.0 with confirmation disabled rejects scheduling with NO_CONFIRM_PIN. In 4.0.1, confirmPin=-2 enables local USB serial confirmation; HELLO escPinEnabled indicates boot-confirmation capability, not necessarily a GPIO. The scheduled boot waits up to 30 seconds for the exact new local serial line ESC CONFIRM; ESC CANCEL or timeout aborts. It never runs the high-output routine on normal boot. With an explicitly configured local switch the request is consumed before any endpoint output and a physical confirmation is mandatory. Boot confirmation precedes network service. Check the last result after boot.
8. Legacy read probes PING, PIDGET, MODEGET, CALGET and ESCGET exist. Use D4 for the authoritative contract. Legacy six-channel control, raw motor writes and unsupported altitude settings are excluded.

## LIVE payload indices

Indices begin at 1 following OK,LIVE. Check valid, imuHealthy, gyroState, failsafe and loopSampleMs before using sampled values. A new reply time alone does not guarantee a new sample.

| # | Field | Meaning |
|---:|---|---|
| 1 | ch1 | corrected RC in µs, 0 when invalid |
| 2 | ch2 | corrected RC in µs, 0 when invalid |
| 3 | ch3 | corrected RC in µs, 0 when invalid |
| 4 | ch4 | corrected RC in µs, 0 when invalid |
| 5 | ch5 | corrected RC in µs, 0 when invalid |
| 6 | ch6 | corrected RC in µs, 0 when invalid |
| 7 | ch7 | corrected RC in µs, 0 when invalid |
| 8 | ch8 | corrected RC in µs, 0 when invalid |
| 9 | source | saved source, 1 AP or 2 PPM |
| 10 | mode | target mode, 1 Angle or 2 Rate |
| 11 | angleMode | boolean Angle target |
| 12 | angleWeight | current Angle fraction 0–1 |
| 13 | blendSeconds | transition duration in seconds |
| 14 | activeSource | 0 invalid or disconnected, 1 AP, 2 PPM |
| 15 | armed | boolean |
| 16 | valid | selected RC signal valid |
| 17 | ageMs | -1 invalid, otherwise ms |
| 18 | armReady | ready for gesture |
| 19 | armHoldMs | elapsed ms |
| 20 | disarmHoldMs | elapsed ms |
| 21 | idleMs | elapsed low-throttle ms |
| 22 | reason | 0 startup, 1 arm gesture, 2 disarm gesture, 3 signal loss, 4 auto-disarm, 5 manual, 6 inhibited, 7 update timeout, 8 init failed |
| 23 | imuHealthy | sensor and calibration gate |
| 24 | rateRoll | bias-corrected °/s |
| 25 | ratePitch | bias-corrected °/s |
| 26 | rateYaw | bias-corrected °/s |
| 27 | accX | corrected g |
| 28 | accY | corrected g |
| 29 | accZ | corrected g |
| 30 | angleRoll | accelerometer ° |
| 31 | anglePitch | accelerometer ° |
| 32 | kalmanRoll | filtered ° |
| 33 | kalmanPitch | filtered ° |
| 34 | m1 | LEDC duty counts, 12 bit, 250 Hz |
| 35 | m2 | LEDC duty counts, 12 bit, 250 Hz |
| 36 | m3 | LEDC duty counts, 12 bit, 250 Hz |
| 37 | m4 | LEDC duty counts, 12 bit, 250 Hz |
| 38 | dtUs | loop period in µs |
| 39 | overruns | periods over 4200 µs |
| 40 | gyroState | 0 idle, 1 running, 2 OK, 3 failed |
| 41 | gyroSamples | accepted samples of 2000 |
| 42 | biasRoll | °/s |
| 43 | biasPitch | °/s |
| 44 | biasYaw | °/s |
| 45 | escState | 0 off, 1 waiting, 2 reserved, 3 done, 4 aborted, 5 failed, 6 requested |
| 46 | escPending | boolean |
| 47 | storageOK | flight settings NVS health |
| 48 | appliedRevision | applied generation during this boot |
| 49 | loopSampleMs | FC millis at last sample |
| 50 | failsafe | boolean |

## Group payloads

Each index starts at 1 immediately after the revision. Limits are parser bounds. Check settings against the actual airframe before use.

### SOURCE

| # | Field | Default | Min | Max | Type |
|---:|---|---:|---:|---:|---|
| 1 | inputSource | 2 | 1 | 2 | int |

### MODE

| # | Field | Default | Min | Max | Type |
|---:|---|---:|---:|---:|---|
| 1 | apFlightMode | 1 | 1 | 2 | int |

### PID

| # | Field | Default | Min | Max | Type |
|---:|---|---:|---:|---:|---|
| 1 | PRateRoll | 1 | 0 | 10 | float32 |
| 2 | PRatePitch | 1 | 0 | 10 | float32 |
| 3 | PRateYaw | 1 | 0 | 10 | float32 |
| 4 | IRateRoll | 5 | 0 | 50 | float32 |
| 5 | IRatePitch | 5 | 0 | 50 | float32 |
| 6 | IRateYaw | 5 | 0 | 50 | float32 |
| 7 | DRateRoll | 0.019 | 0 | 0.25 | float32 |
| 8 | DRatePitch | 0.019 | 0 | 0.25 | float32 |
| 9 | DRateYaw | 0 | 0 | 0.25 | float32 |
| 10 | PAngleRoll | 2 | 0 | 15 | float32 |
| 11 | PAnglePitch | 2 | 0 | 15 | float32 |
| 12 | IAngleRoll | 0 | 0 | 20 | float32 |
| 13 | IAnglePitch | 0 | 0 | 20 | float32 |
| 14 | DAngleRoll | 0 | 0 | 1 | float32 |
| 15 | DAnglePitch | 0 | 0 | 1 | float32 |

### STICK

| # | Field | Default | Min | Max | Type |
|---:|---|---:|---:|---:|---|
| 1 | angleScale | 0.15 | 0.01 | 0.15 | float32 |
| 2 | rateScale | 0.15 | 0.01 | 0.5 | float32 |
| 3 | yawScale | 0.15 | 0.01 | 0.5 | float32 |
| 4 | modeBlendSeconds | 0.3 | 0.05 | 2 | float32 |

### RX

| # | Field | Default | Min | Max | Type |
|---:|---|---:|---:|---:|---|
| 1 | flightModeChannel | 5 | 5 | 8 | int |
| 2 | modeLow | 1400 | 1000 | 1499 | int |
| 3 | modeHigh | 1600 | 1501 | 2000 | int |
| 4 | ppmTimeoutMs | 100 | 50 | 500 | int |
| 5 | apTimeoutMs | 100 | 60 | 300 | int |
| 6 | reverse1 | 0 | 0 | 1 | int |
| 7 | reverse2 | 0 | 0 | 1 | int |
| 8 | reverse3 | 0 | 0 | 1 | int |
| 9 | reverse4 | 0 | 0 | 1 | int |
| 10 | reverse5 | 0 | 0 | 1 | int |
| 11 | reverse6 | 0 | 0 | 1 | int |
| 12 | reverse7 | 0 | 0 | 1 | int |
| 13 | reverse8 | 0 | 0 | 1 | int |

### ARMING

| # | Field | Default | Min | Max | Type |
|---:|---|---:|---:|---:|---|
| 1 | armHoldMs | 5000 | 1000 | 15000 | int |
| 2 | disarmHoldMs | 1000 | 100 | 5000 | int |
| 3 | autoDisarmMs | 15000 | 1000 | 120000 | int |
| 4 | throttleLow | 1050 | 1000 | 1100 | int |
| 5 | yawRight | 1900 | 1700 | 2000 | int |
| 6 | yawLeft | 1100 | 1000 | 1300 | int |
| 7 | yawNeutralBand | 100 | 10 | 150 | int |
| 8 | throttleMovement | 20 | 1 | 100 | int |

### ACCEL

| # | Field | Default | Min | Max | Type |
|---:|---|---:|---:|---:|---|
| 1 | offsetX | -0.04 | -0.5 | 0.5 | float32 |
| 2 | offsetY | 0.02 | -0.5 | 0.5 | float32 |
| 3 | offsetZ | 0.17 | -0.5 | 0.5 | float32 |



### D4 firmware 1.0.0 additions (wire version unchanged)
USB CDC 115200, newline-framed D4 messages; responses use the same D4 format. USB config requests run through the existing transport mutex and ownership lease. INFO returns OK,INFO,AREION_D4,1.0.0,deviceId,setupReady (0/1). USBCLAIM uses boot and nonce, only over physical USB. USBKEY returns the private stored Wi-Fi edit key only over USB when disarmed and not calibrating. USB ownership cannot be reused on Wi-Fi. USB RC and ARM commands are refused. ACT SETUP_COMPLETE persists a verified marker when all required groups are saved and the FC is disarmed, IMU healthy, gyro ready and ESC calibration not pending. Until completion, arming is inhibited but receiver telemetry works. ACT FLASH_PREP is USB-only, requires disarmed/no valid RX/gyro ready/no pending ESC, and locks outputs until reboot. The published HTTPS console origin is allowlisted, with local-network preflight support. Browser permission is still required. No OTA upload endpoint.
