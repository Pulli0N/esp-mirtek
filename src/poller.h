#pragma once

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>
#include "cc1101.h"
#include "protocol.h"

class Poller {
 public:
  explicit Poller(CC1101 &radio);
  bool begin(bool scan_all = false);
  bool radioOk() const { return radio_ok_; }

  void setMeterAddress(uint16_t addr) { meter_addr_ = addr; }
  void setPollInterval(uint32_t seconds) { poll_interval_s_ = seconds; }
  void setScanAll(bool all);
  void requestPoll();
  void requestScan();

  MeterData state();
  uint32_t revision();

 private:
  static void taskTrampoline(void *arg);
  void taskLoop();
  bool pollOnce(MeterData &result);
  bool probeChannel(uint16_t addr, uint8_t ch);
  void publishState(const MeterData &data);
  int16_t loadSavedChannel(bool any_channel);
  bool saveChannel(uint8_t ch);
  uint8_t channelAt(uint8_t idx) const;
  uint8_t channelCount() const;

  CC1101 &radio_;
  bool radio_ok_{false};

  TaskHandle_t task_{nullptr};
  SemaphoreHandle_t mutex_{nullptr};
  MeterData state_;
  uint32_t revision_{0};

  volatile uint16_t meter_addr_{0};
  volatile uint32_t poll_interval_s_{300};
  volatile bool scan_all_{false};
  volatile bool rescan_requested_{false};

  uint8_t scan_ch_{20};
  uint8_t scan_idx_{3};
  bool scan_locked_{false};
  uint32_t poll_count_{0};
};
