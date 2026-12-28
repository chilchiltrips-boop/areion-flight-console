#include "ZebjusRcState.h"

bool ZebjusRcState::validConfig(const Config& c) {
  if (c.expectedChannels && (c.expectedChannels < 4 || c.expectedChannels > MaxChannels)) return false;
  const uint8_t limit = c.expectedChannels ? c.expectedChannels : MaxChannels;
  const uint8_t channels[] = {c.rollChannel, c.pitchChannel, c.throttleChannel, c.yawChannel};
  for (unsigned i = 0; i < 4; ++i) {
    if (!channels[i] || channels[i] > limit) return false;
    for (unsigned j = 0; j < i; ++j) if (channels[i] == channels[j]) return false;
    if (c.flightModeChannel == channels[i]) return false;
  }
  if (c.flightModeChannel > limit || (c.requireFlightMode && !c.flightModeChannel)) return false;
  if (c.pulseMin < 750 || c.pulseMax > 2250 ||
      c.pulseMin >= c.pulseCenter || c.pulseCenter >= c.pulseMax ||
      c.throttleLow < c.pulseMin || c.throttleLow >= c.pulseCenter ||
      c.yawLeft < c.pulseMin || c.yawRight > c.pulseMax ||
      !c.yawNeutralBand || c.yawNeutralBand >= c.pulseCenter ||
      c.yawLeft >= int(c.pulseCenter) - int(c.yawNeutralBand) ||
      c.yawRight <= int(c.pulseCenter) + int(c.yawNeutralBand) ||
      c.modeLow < c.pulseMin || c.modeHigh > c.pulseMax ||
      c.modeLow >= c.pulseCenter || c.modeHigh <= c.pulseCenter) return false;
  if (c.armHoldMs < 100 || c.armHoldMs > 60000 ||
      c.disarmHoldMs < 100 || c.disarmHoldMs > 60000 ||
      c.autoDisarmMs > 3600000 || !c.throttleMovement ||
      c.throttleMovement > c.pulseMax - c.pulseMin ||
      c.signalTimeoutMs < 50 || c.signalTimeoutMs > 2000 ||
      c.updateTimeoutMs < 20 || c.updateTimeoutMs > 2000) return false;
  return true;
}

bool ZebjusRcState::begin(const Config& c) {
  end();
  if (!validConfig(c)) { initFailed(); return false; }
  c_ = c;
  started_ = true;
  s_.status = Status::Disarmed;
  return true;
}

void ZebjusRcState::end() {
  s_ = State{};
  started_ = haveUpdate_ = seenFrame_ = false;
  resetGestures();
}

void ZebjusRcState::initFailed() {
  end();
  s_.status = Status::InitFailed;
  s_.reason = Reason::InitFailed;
}

void ZebjusRcState::resetGestures() {
  armHolding_ = disarmHolding_ = false;
  s_.armReady = false;
  s_.armElapsedMs = s_.disarmElapsedMs = s_.idleElapsedMs = 0;
  armStart_ = disarmStart_ = lastMovement_ = 0;
  throttleAnchor_ = 0;
}

void ZebjusRcState::disarm(Reason r, Status st) {
  s_.armed = false;
  s_.reason = r;
  s_.status = st;
  resetGestures();
}

void ZebjusRcState::forceDisarm() {
  if (started_) disarm(Reason::Manual, Status::Disarmed);
}

void ZebjusRcState::clearChannels() {
  s_.signalValid = false;
  s_.channelCount = 0;
  s_.flightMode = FlightMode::Unknown;
  for (unsigned i = 0; i < MaxChannels; ++i) s_.raw[i] = s_.channels[i] = 0;
}

uint16_t ZebjusRcState::correct(uint16_t v, uint8_t i) const {
  if (!c_.reverse[i]) return v;
  // Piecewise reflection preserves center and swaps both endpoints, even
  // when the configured range is asymmetric about center.
  uint32_t lo = c_.pulseMin, mid = c_.pulseCenter, hi = c_.pulseMax;
  if (v <= mid) return uint16_t(mid + ((mid - v) * (hi - mid) + (mid-lo)/2) / (mid-lo));
  return uint16_t(mid - ((v - mid) * (mid - lo) + (hi-mid)/2) / (hi-mid));
}

const ZebjusRcState::State& ZebjusRcState::update(
    uint32_t now, bool running, bool haveFrame, uint32_t captureMs,
    uint32_t sequence, uint8_t count, const uint16_t* raw, bool armAllowed) {
  if (!started_) return s_;
  const bool loopGap = haveUpdate_ && uint32_t(now - lastUpdate_) > c_.updateTimeoutMs;
  haveUpdate_ = true;
  lastUpdate_ = now;
  const uint32_t age = haveFrame ? uint32_t(now - captureMs) : UINT32_MAX;
  s_.signalAgeMs = age;
  bool good = running && haveFrame && raw && age < c_.signalTimeoutMs &&
    count >= 4 && count <= MaxChannels &&
    (!c_.expectedChannels || count == c_.expectedChannels) &&
    c_.rollChannel <= count && c_.pitchChannel <= count &&
    c_.throttleChannel <= count && c_.yawChannel <= count &&
    (!c_.requireFlightMode || c_.flightModeChannel <= count);
  if (good) {
    for (unsigned i = 0; i < count; ++i)
      if (raw[i] < c_.pulseMin || raw[i] > c_.pulseMax) { good = false; break; }
  }
  if (!good) {
    clearChannels();
    disarm(Reason::SignalLost, Status::SignalLost);
    seenFrame_ = false;
    return s_;
  }
  const bool newFrame = !seenFrame_ || sequence != lastSequence_ || captureMs != lastCapture_;
  const bool captureGap = seenFrame_ && newFrame &&
    uint32_t(captureMs - lastCapture_) >= c_.signalTimeoutMs;
  const bool countChanged = s_.signalValid && s_.channelCount != count;
  if (newFrame) { seenFrame_ = true; lastCapture_ = captureMs; lastSequence_ = sequence; }
  s_.signalValid = true;
  s_.channelCount = count;
  for (unsigned i = 0; i < MaxChannels; ++i) {
    s_.raw[i] = i < count ? raw[i] : 0;
    s_.channels[i] = i < count ? correct(raw[i], i) : 0;
  }
  if (c_.flightModeChannel && c_.flightModeChannel <= count) {
    const auto mode = s_.channels[c_.flightModeChannel - 1];
    if (mode < c_.modeLow) s_.flightMode = FlightMode::Angle;
    else if (mode > c_.modeHigh) s_.flightMode = FlightMode::Rate;
    // Retain last known mode in the middle band.
  } else {
    s_.flightMode = FlightMode::Unknown;
  }
  if (!armAllowed) {
    disarm(Reason::Inhibited, Status::Inhibited);
    return s_;
  }
  if (loopGap || captureGap || countChanged) {
    // Even if a good frame has just arrived, never bridge a signal/loop gap.
    if (loopGap) disarm(Reason::UpdateTimeout, Status::UpdateTimeout);
    else disarm(Reason::SignalLost, Status::SignalLost);
    s_.flightMode = FlightMode::Unknown;
    return s_;
  }
  // Gesture time advances only on a newly decoded receiver frame.
  if (!newFrame) return s_;
  const auto throttle = s_.channels[c_.throttleChannel - 1];
  const auto yaw = s_.channels[c_.yawChannel - 1];
  const bool low = throttle <= c_.throttleLow;
  const bool neutral = yaw >= c_.pulseCenter - c_.yawNeutralBand &&
                       yaw <= c_.pulseCenter + c_.yawNeutralBand;
  if (!s_.armed) {
    s_.status = Status::Disarmed;
    s_.idleElapsedMs = 0;
    const bool modeOK = !c_.requireFlightMode || s_.flightMode != FlightMode::Unknown;
    // After startup, a fault or a disarm, first observe centered yaw at low
    // throttle; a stick held right during startup/recovery cannot arm.
    if (!low || !modeOK) s_.armReady = false;
    else if (neutral) s_.armReady = true;
    if (s_.armReady && low && modeOK && yaw >= c_.yawRight) {
      if (!armHolding_) { armHolding_ = true; armStart_ = captureMs; }
      s_.armElapsedMs = uint32_t(captureMs - armStart_);
      s_.status = Status::ArmHolding;
      if (s_.armElapsedMs >= c_.armHoldMs) {
        s_.armed = true;
        resetGestures();
        s_.reason = Reason::ArmGesture;
        s_.status = Status::Armed;
        lastMovement_ = captureMs;
        throttleAnchor_ = throttle;
      }
    } else {
      armHolding_ = false;
      s_.armElapsedMs = 0;
    }
    return s_;
  }

  s_.status = Status::Armed;
  if (low && yaw <= c_.yawLeft) {
    if (!disarmHolding_) { disarmHolding_ = true; disarmStart_ = captureMs; }
    s_.disarmElapsedMs = uint32_t(captureMs - disarmStart_);
    s_.status = Status::DisarmHolding;
    if (s_.disarmElapsedMs >= c_.disarmHoldMs) {
      disarm(Reason::DisarmGesture, Status::Disarmed);
      return s_;
    }
  } else {
    disarmHolding_ = false;
    s_.disarmElapsedMs = 0;
  }
  const uint16_t move = throttle >= throttleAnchor_ ?
    throttle - throttleAnchor_ : throttleAnchor_ - throttle;
  if (!low || move >= c_.throttleMovement) {
    throttleAnchor_ = throttle;
    lastMovement_ = captureMs;
  }
  s_.idleElapsedMs = low ? uint32_t(captureMs - lastMovement_) : 0;
  if (low && c_.autoDisarmMs && s_.idleElapsedMs >= c_.autoDisarmMs) {
    disarm(Reason::AutoDisarm, Status::Disarmed);
  }
  return s_;
}

const char* ZebjusRcState::statusText(Status s) {
  switch (s) {
    case Status::NotStarted: return "NOT_STARTED";
    case Status::Disarmed: return "DISARMED";
    case Status::ArmHolding: return "ARM_HOLD";
    case Status::Armed: return "ARMED";
    case Status::DisarmHolding: return "DISARM_HOLD";
    case Status::SignalLost: return "SIGNAL_LOST";
    case Status::Inhibited: return "INHIBITED";
    case Status::UpdateTimeout: return "UPDATE_TIMEOUT";
    case Status::InitFailed: return "INIT_FAILED";
  }
  return "UNKNOWN";
}

const char* ZebjusRcState::reasonText(Reason r) {
  switch (r) {
    case Reason::Startup: return "STARTUP";
    case Reason::ArmGesture: return "ARM_GESTURE";
    case Reason::DisarmGesture: return "DISARM_GESTURE";
    case Reason::SignalLost: return "SIGNAL_LOST";
    case Reason::AutoDisarm: return "AUTO_DISARM";
    case Reason::Manual: return "MANUAL";
    case Reason::Inhibited: return "INHIBITED";
    case Reason::UpdateTimeout: return "UPDATE_TIMEOUT";
    case Reason::InitFailed: return "INIT_FAILED";
  }
  return "UNKNOWN";
}

const char* ZebjusRcState::flightModeText(FlightMode m) {
  switch (m) {
    case FlightMode::Unknown: return "UNKNOWN";
    case FlightMode::Angle: return "ANGLE";
    case FlightMode::Rate: return "RATE";
  }
  return "UNKNOWN";
}
