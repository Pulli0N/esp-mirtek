#pragma once

#include <Arduino.h>
#include <cstdint>

namespace esphome {

inline uint32_t millis() { return ::millis(); }
inline uint32_t micros() { return ::micros(); }
inline void delay(uint32_t ms) { ::delay(ms); }
inline void delayMicroseconds(uint32_t us) { ::delayMicroseconds(us); }
inline void yield() { ::yield(); }

inline bool get_mac_address_raw(uint8_t *mac) {
  uint64_t m = ESP.getEfuseMac();
  for (int i = 0; i < 6; i++)
    mac[i] = (uint8_t) ((m >> (8 * i)) & 0xFF);
  return true;
}

}  // namespace esphome
