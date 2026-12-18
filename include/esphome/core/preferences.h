#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <Preferences.h>
#include "esphome/core/helpers.h"

namespace esphome {

class ESPPreferenceObject {
 public:
  ESPPreferenceObject() = default;
  ESPPreferenceObject(uint32_t key, size_t len) : key_(key), len_(len) {}

  template<typename T> bool load(T *dst) const {
    if (sizeof(T) != len_)
      return false;
    Preferences p;
    if (!p.begin("nartis_nvs", true))
      return false;
    char k[9];
    snprintf(k, sizeof(k), "%08X", (unsigned) key_);
    size_t n = p.getBytes(k, dst, sizeof(T));
    p.end();
    return n == sizeof(T);
  }

  template<typename T> bool save(const T *src) const {
    if (sizeof(T) != len_)
      return false;
    Preferences p;
    if (!p.begin("nartis_nvs", false))
      return false;
    char k[9];
    snprintf(k, sizeof(k), "%08X", (unsigned) key_);
    size_t n = p.putBytes(k, src, sizeof(T));
    p.end();
    return n == sizeof(T);
  }

 private:
  uint32_t key_{0};
  size_t len_{0};
};

class ESPPreferences {
 public:
  template<typename T> ESPPreferenceObject make_preference(uint32_t key, bool in_flash = false) {
    (void) in_flash;
    return ESPPreferenceObject(key, sizeof(T));
  }
  ESPPreferenceObject make_preference(size_t len, uint32_t key, bool in_flash = false) {
    (void) in_flash;
    return ESPPreferenceObject(key, len);
  }
  bool sync() { return true; }
};

extern ESPPreferences *global_preferences;

}  // namespace esphome
