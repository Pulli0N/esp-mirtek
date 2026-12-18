#pragma once

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>
#include "cc1101.h"
#include "protocol.h"
#include "settings.h"

struct NartisRuntime;

class Poller {
 public:
  explicit Poller(CC1101 &radio);
  bool begin(const MeterProfile &profile);
  bool radioOk() const { return radio_ok_; }

  void applyProfile(const MeterProfile &profile);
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
  uint16_t channelCount() const;

  void handleProfileChange_();
  void resetMirtekScan_();
  void stepMirtek_();
  void stepNartis_();

  CC1101 &radio_;
  bool radio_ok_{false};

  TaskHandle_t task_{nullptr};
  SemaphoreHandle_t mutex_{nullptr};
  SemaphoreHandle_t cfg_mutex_{nullptr};
  MeterData state_;
  uint32_t revision_{0};

  // Обмен с main-потоком.
  MeterProfile pending_pf_;
  volatile bool profile_changed_{false};
  volatile bool want_poll_{false};
  volatile bool want_scan_{false};

  // Активный профиль (изменяется только задачей опроса).
  MeterProfile active_pf_;
  uint8_t active_protocol_{METER_PROTO_MIRTEK};

  // Миртек.
  uint16_t meter_addr_{0};
  uint32_t poll_interval_s_{300};
  bool scan_all_{false};
  bool rescan_requested_{false};
  uint8_t scan_ch_{20};
  uint8_t scan_idx_{3};
  bool scan_locked_{false};
  uint32_t poll_count_{0};
  MeterData last_state_;
  bool have_last_{false};

  // Нартис (RF433 / RF433-2).
  NartisRuntime *nartis_{nullptr};
};
