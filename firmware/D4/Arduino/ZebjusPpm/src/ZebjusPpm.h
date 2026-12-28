/*
MIT License

Copyright (c) 2026 ZEBJUS LLP

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
*/
// Zebjus PPM: independent PPM-SUM reader. Original implementation, MIT.
#pragma once
#include <Arduino.h>
#include <driver/rmt_rx.h>
#include <freertos/FreeRTOS.h>
namespace ppm_detail {
constexpr unsigned MAX_CHANNELS = 16;
struct Frame {
  uint16_t us[MAX_CHANNELS] = {};
  uint8_t count = 0;
  bool positivePulse = true;
};

}  // namespace ppm_detail

#if defined(CONFIG_IDF_TARGET_ESP32C3)
constexpr uint8_t ZEBJUS_DEFAULT_PPM_PIN=10;
#elif defined(CONFIG_IDF_TARGET_ESP32C6)
constexpr uint8_t ZEBJUS_DEFAULT_PPM_PIN=18;
#else
#error "Zebjus PPM: unsupported board target."
#endif

class ZebjusPpm {
public:
  struct Config {
    uint8_t pin = ZEBJUS_DEFAULT_PPM_PIN;             // Zebjus PPM input: D10 on XIAO
    uint8_t expectedChannels = 0; // Auto-detect 4..16; nonzero requires that count
    int edge = RISING;           // Measure rising-to-rising or falling-to-falling
    uint16_t syncIdleUs = 3000;   // Continuous idle level, not edge interval
    uint16_t lossTimeoutMs = 150;
  };
  struct Snapshot {
    ppm_detail::Frame frame;
    int64_t receivedAtUs = 0;     // RX-done callback time; diagnostic timestamp
    uint32_t validFrames = 0, invalidFrames = 0, captures = 0;
    uint32_t resyncDiscards = 0, receiveErrors = 0;
    uint32_t lastCallbackUs = 0, maxCallbackUs = 0;
    uint32_t lastSymbols = 0;
    uint32_t ageMs = UINT32_MAX;
    int32_t lastError = ESP_OK;
    bool running = false, fresh = false;
  };

  ZebjusPpm() = default;
  ZebjusPpm(const ZebjusPpm&) = delete;
  ZebjusPpm& operator=(const ZebjusPpm&) = delete;
  // Keep this object alive for the entire sketch (declare it globally).
  // Call begin/end from the Arduino loop task, never from an ISR.
  bool begin(const Config& config);
  void end();
  Snapshot snapshot(); // Atomically copies channels, timestamp and counters.

private:
  static bool IRAM_ATTR onReceive(rmt_channel_handle_t channel,
                                 const rmt_rx_done_event_data_t* event, void* context);
  bool IRAM_ATTR receiveDone(const rmt_rx_done_event_data_t* event);
  Config config_;
  Snapshot state_;
  portMUX_TYPE mux_ = portMUX_INITIALIZER_UNLOCKED;
  rmt_channel_handle_t channel_ = nullptr;
  rmt_symbol_word_t symbols_[48] = {};
  rmt_receive_config_t receiveConfig_ = {};
  bool enabled_ = false;
  volatile bool running_ = false;
  bool synchronized_ = false;
};

// PulsePosition-style interface for Zebjus PPM.
// Do not include the Teensy PulsePosition library alongside this header.
// Auto-detects frames; exposes at most eight channels for the example's float[8].
class PulsePositionInput {
public:
  explicit PulsePositionInput(int polarity = RISING);
  bool begin(uint8_t pin);
  int available();                 // Unread channel count, capped at 8; otherwise 0
  float read(uint8_t channel);     // 1-based; last exposed channel consumes frame
  ZebjusPpm::Snapshot diagnostics() { return reader_.snapshot(); }
  void end();
private:
  ZebjusPpm reader_;
  ZebjusPpm::Snapshot latched_;
  uint32_t lastSequence_ = 0;
  int polarity_;
  bool pending_ = false;
};

// Optional eight-channel RC policy. The original low-level APIs above are unchanged.
#include "ZebjusRcState.h"
class ZebjusPpmControl {
public:
  struct Config : ZebjusRcState::Config {
    uint8_t pin = ZEBJUS_DEFAULT_PPM_PIN;
    int edge = RISING;
    uint16_t syncIdleUs = 3000;
  };
  using State = ZebjusRcState::State;
  using Status = ZebjusRcState::Status;
  using Reason = ZebjusRcState::Reason;
  using FlightMode = ZebjusRcState::FlightMode;

  bool begin(const Config& config);
  void end();
  // Call in every control-loop iteration; false immediately inhibits arming
  // and disarms. Pass real IMU/timing/kill-switch safety conditions in a FC.
  const State& update(bool armAllowed = true);
  void forceDisarm() { logic_.forceDisarm(); }
  const State& state() const { return logic_.state(); }
  bool isArmed() const { return state().armed; }
  bool isSignalValid() const { return state().signalValid; }
  uint8_t channelCount() const { return state().channelCount; }
  uint16_t read(uint8_t ch) const { return ch && ch <= channelCount() ? state().channels[ch-1] : 0; }
  uint16_t raw(uint8_t ch) const { return ch && ch <= channelCount() ? state().raw[ch-1] : 0; }
  uint16_t roll() const { return read(config_.rollChannel); }
  uint16_t pitch() const { return read(config_.pitchChannel); }
  uint16_t throttle() const { return read(config_.throttleChannel); }
  uint16_t yaw() const { return read(config_.yawChannel); }
  const char* statusText() const { return ZebjusRcState::statusText(state().status); }
  const char* reasonText() const { return ZebjusRcState::reasonText(state().reason); }
  const char* flightModeText() const { return ZebjusRcState::flightModeText(state().flightMode); }
  ZebjusPpm::Snapshot diagnostics() { return reader_.snapshot(); }

private:
  Config config_;
  ZebjusPpm reader_;
  ZebjusRcState logic_;
  bool started_ = false;
};
