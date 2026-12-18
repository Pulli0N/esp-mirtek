#pragma once

#include <Arduino.h>
#include <vector>

enum MeterProtocol : uint8_t {
  METER_PROTO_MIRTEK = 0,
  METER_PROTO_NARTIS_RF433 = 1,
  METER_PROTO_NARTIS_RF433_2 = 2,
};

struct MeterProfile {
  String name;
  uint8_t protocol{METER_PROTO_MIRTEK};
  String address;           // номер Миртек (цифры) или серийник Нартис (12 цифр)
  uint32_t poll_interval_s{300};
  bool scan_all_channels{false};
  int32_t freq_offset_hz{0};
};

static constexpr uint8_t MAX_PROFILES = 8;

struct Settings {
  String wifi_ssid;
  String wifi_pass;

  String mqtt_host;
  uint16_t mqtt_port = 1883;
  String mqtt_user;
  String mqtt_pass;
  String mqtt_prefix = "mirtek";
  bool mqtt_discovery = true;

  std::vector<MeterProfile> profiles;
  uint8_t active_profile{0};

  String web_user = "admin";
  String web_pass = "mirtek1234";

  String hostname = "esp-mirtek";
};

Settings loadSettings();
bool saveSettings(const Settings &s);
void clearSettings();
