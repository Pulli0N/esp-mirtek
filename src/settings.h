#pragma once

#include <Arduino.h>

struct Settings {
  String wifi_ssid;
  String wifi_pass;

  String mqtt_host;
  uint16_t mqtt_port = 1883;
  String mqtt_user;
  String mqtt_pass;
  String mqtt_prefix = "mirtek";
  bool mqtt_discovery = true;

  uint16_t meter_address = 0;   // задаётся в WebUI
  uint32_t poll_interval_s = 300;
  bool scan_all_channels = false;  // временно: перебор всех 0..255 вместо сетки

  String web_user = "admin";
  String web_pass = "mirtek1234";

  String hostname = "esp-mirtek";
};

Settings loadSettings();
bool saveSettings(const Settings &s);
void clearSettings();
