#include "ZebjusPpm.h"
#include <esp_timer.h>

bool ZebjusPpmControl::begin(const Config& config) {
  end(); // Reconfiguration always disarms first.
  if (!logic_.begin(config)) return false;
  ZebjusPpm::Config input;
  input.pin = config.pin;
  input.expectedChannels = config.expectedChannels;
  input.edge = config.edge;
  input.syncIdleUs = config.syncIdleUs;
  input.lossTimeoutMs = uint16_t(config.signalTimeoutMs);
  if (!reader_.begin(input)) {
    logic_.initFailed();
    return false;
  }
  config_ = config;
  started_ = true;
  return true;
}

void ZebjusPpmControl::end() {
  if (started_) reader_.end();
  started_ = false;
  logic_.end();
}

const ZebjusPpmControl::State& ZebjusPpmControl::update(bool armAllowed) {
  if (!started_) return logic_.state();
  const auto rx = reader_.snapshot();
  const uint32_t now = uint32_t(esp_timer_get_time() / 1000);
  const uint32_t capture = uint32_t(rx.receivedAtUs / 1000);
  return logic_.update(now, rx.running, rx.validFrames != 0, capture,
                       rx.validFrames, rx.frame.count, rx.frame.us, armAllowed);
}
