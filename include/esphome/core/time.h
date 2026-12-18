#pragma once

#include <ctime>
#include <cstdint>

namespace esphome {

struct ESPTime {
  uint16_t year{0};
  uint8_t month{0};
  uint8_t day_of_month{0};
  uint8_t hour{0};
  uint8_t minute{0};
  uint8_t second{0};
  uint8_t day_of_week{0};
  bool valid{false};

  bool is_valid() const { return valid; }

  static ESPTime from_epoch_utc(time_t epoch) {
    ESPTime t;
    if (epoch <= 0)
      return t;
    struct tm tm_utc;
    if (gmtime_r(&epoch, &tm_utc) == nullptr)
      return t;
    t.year = (uint16_t) (tm_utc.tm_year + 1900);
    t.month = (uint8_t) (tm_utc.tm_mon + 1);
    t.day_of_month = (uint8_t) tm_utc.tm_mday;
    t.hour = (uint8_t) tm_utc.tm_hour;
    t.minute = (uint8_t) tm_utc.tm_min;
    t.second = (uint8_t) tm_utc.tm_sec;
    t.day_of_week = (uint8_t) (tm_utc.tm_wday + 1);
    t.valid = true;
    return t;
  }
};

}  // namespace esphome
