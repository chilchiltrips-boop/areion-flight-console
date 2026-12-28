#pragma once
#include <stdint.h>

// Hardware-independent RC policy. All times are milliseconds, values are us.
// Use a single loop/task. No motor/PWM output is provided by this class.
class ZebjusRcState {
public:
  static constexpr uint8_t MaxChannels = 8;
  enum class Status : uint8_t { NotStarted, Disarmed, ArmHolding, Armed,
    DisarmHolding, SignalLost, Inhibited, UpdateTimeout, InitFailed };
  enum class Reason : uint8_t { Startup, ArmGesture, DisarmGesture,
    SignalLost, AutoDisarm, Manual, Inhibited, UpdateTimeout, InitFailed };
  enum class FlightMode : uint8_t { Unknown, Angle, Rate };

  struct Config {
    uint8_t expectedChannels = 0; // 0 = auto (4..8), or exact count
    uint8_t rollChannel = 1, pitchChannel = 2, throttleChannel = 3, yawChannel = 4;
    uint8_t flightModeChannel = 5; // 0 disables mode status
    bool reverse[MaxChannels] = {}; // index 0 = CH1; applied before gestures
    uint16_t pulseMin = 900, pulseCenter = 1500, pulseMax = 2100;
    uint16_t throttleLow = 1050, yawLeft = 1100, yawRight = 1900;
    uint16_t yawNeutralBand = 100;
    uint16_t modeLow = 1400, modeHigh = 1600;
    bool requireFlightMode = false;
    uint32_t armHoldMs = 5000, disarmHoldMs = 1000;
    uint32_t autoDisarmMs = 15000; // 0 disables low-throttle inactivity disarm
    uint16_t throttleMovement = 20;
    uint32_t signalTimeoutMs = 100, updateTimeoutMs = 100;
  };

  struct State {
    uint16_t raw[MaxChannels] = {};
    uint16_t channels[MaxChannels] = {};
    uint8_t channelCount = 0;
    bool signalValid = false, armed = false, armReady = false;
    uint32_t signalAgeMs = UINT32_MAX;
    uint32_t armElapsedMs = 0, disarmElapsedMs = 0, idleElapsedMs = 0;
    Status status = Status::NotStarted;
    Reason reason = Reason::Startup; // last arm/disarm/fault reason
    FlightMode flightMode = FlightMode::Unknown;
  };

  static bool validConfig(const Config& c);
  bool begin(const Config& c);
  void end();
  void initFailed();
  void forceDisarm();
  // Capture time and loop time use the same monotonic, wrapping ms clock.
  // Frame input is atomic and either entirely valid or rejected.
  const State& update(uint32_t now, bool running, bool haveFrame,
                      uint32_t captureMs, uint32_t sequence,
                      uint8_t count, const uint16_t* raw, bool armAllowed = true);
  const State& state() const { return s_; }
  static const char* statusText(Status s);
  static const char* reasonText(Reason r);
  static const char* flightModeText(FlightMode m);

private:
  void resetGestures();
  void disarm(Reason r, Status st);
  void clearChannels();
  uint16_t correct(uint16_t raw, uint8_t i) const;
  Config c_;
  State s_;
  bool started_ = false, haveUpdate_ = false, seenFrame_ = false;
  bool armHolding_ = false, disarmHolding_ = false;
  uint32_t lastUpdate_ = 0, lastCapture_ = 0, lastSequence_ = 0;
  uint32_t armStart_ = 0, disarmStart_ = 0, lastMovement_ = 0;
  uint16_t throttleAnchor_ = 0;
};
