#include "settings.h"

#include <Preferences.h>

static const char *NS = "mirtek_cfg";

static MeterProfile defaultProfile() {
  MeterProfile p;
  p.name = "Счётчик 1";
  p.protocol = METER_PROTO_MIRTEK;
  p.address = "";
  p.poll_interval_s = 300;
  p.scan_all_channels = false;
  return p;
}

static void normalize(Settings &s) {
  if (s.mqtt_port == 0)
    s.mqtt_port = 1883;
  if (s.mqtt_prefix.length() == 0)
    s.mqtt_prefix = "mirtek";
  if (s.hostname.length() == 0)
    s.hostname = "esp-mirtek";
  if (s.web_user.length() == 0)
    s.web_user = "admin";
  if (s.web_pass.length() == 0)
    s.web_pass = "mirtek1234";

  if (s.profiles.empty())
    s.profiles.push_back(defaultProfile());
  if (s.profiles.size() > MAX_PROFILES)
    s.profiles.resize(MAX_PROFILES);
  for (size_t i = 0; i < s.profiles.size(); i++) {
    MeterProfile &p = s.profiles[i];
    if (p.name.length() == 0)
      p.name = String("Счётчик ") + String((unsigned) (i + 1));
    if (p.protocol > METER_PROTO_NARTIS_RF433_2)
      p.protocol = METER_PROTO_MIRTEK;
    if (p.poll_interval_s < 10)
      p.poll_interval_s = 300;
    if (p.freq_offset_hz < -200000 || p.freq_offset_hz > 200000)
      p.freq_offset_hz = 0;
  }
  if (s.active_profile >= s.profiles.size())
    s.active_profile = 0;
}

Settings loadSettings() {
  Settings s;
  Preferences p;
  if (!p.begin(NS, true))
    return s;

  s.wifi_ssid = p.getString("wifi_ssid", "");
  s.wifi_pass = p.getString("wifi_pass", "");
  s.mqtt_host = p.getString("mqtt_host", "");
  s.mqtt_port = (uint16_t) p.getUShort("mqtt_port", 1883);
  s.mqtt_user = p.getString("mqtt_user", "");
  s.mqtt_pass = p.getString("mqtt_pass", "");
  s.mqtt_prefix = p.getString("mqtt_prefix", "mirtek");
  s.mqtt_discovery = p.getBool("mqtt_disc", true);
  s.web_user = p.getString("web_user", "admin");
  s.web_pass = p.getString("web_pass", "mirtek1234");
  s.hostname = p.getString("hostname", "esp-mirtek");

  uint8_t count = p.getUChar("pf_count", 0);
  if (count > MAX_PROFILES)
    count = MAX_PROFILES;
  for (uint8_t i = 0; i < count; i++) {
    String pfx = String("pf") + String(i) + "_";
    MeterProfile mp;
    mp.name = p.getString((pfx + "name").c_str(), "");
    mp.protocol = p.getUChar((pfx + "proto").c_str(), METER_PROTO_MIRTEK);
    mp.address = p.getString((pfx + "addr").c_str(), "");
    mp.poll_interval_s = p.getUInt((pfx + "int").c_str(), 300);
    mp.scan_all_channels = p.getBool((pfx + "scan").c_str(), false);
    mp.freq_offset_hz = p.getInt((pfx + "freq").c_str(), 0);
    s.profiles.push_back(mp);
  }

  // Миграция со старого одно-счётчикового формата.
  if (s.profiles.empty()) {
    uint16_t legacy_addr = (uint16_t) p.getUShort("meter_addr", 0);
    uint32_t legacy_interval = p.getUInt("poll_int", 300);
    bool legacy_scan = p.getBool("scan_all", false);
    MeterProfile mp = defaultProfile();
    if (legacy_addr != 0)
      mp.address = String(legacy_addr);
    mp.poll_interval_s = legacy_interval;
    mp.scan_all_channels = legacy_scan;
    s.profiles.push_back(mp);
  }
  s.active_profile = p.getUChar("pf_active", 0);
  p.end();

  normalize(s);
  return s;
}

bool saveSettings(const Settings &s) {
  Preferences p;
  if (!p.begin(NS, false))
    return false;
  p.putString("wifi_ssid", s.wifi_ssid);
  p.putString("wifi_pass", s.wifi_pass);
  p.putString("mqtt_host", s.mqtt_host);
  p.putUShort("mqtt_port", s.mqtt_port);
  p.putString("mqtt_user", s.mqtt_user);
  p.putString("mqtt_pass", s.mqtt_pass);
  p.putString("mqtt_prefix", s.mqtt_prefix);
  p.putBool("mqtt_disc", s.mqtt_discovery);
  p.putString("web_user", s.web_user);
  p.putString("web_pass", s.web_pass);
  p.putString("hostname", s.hostname);

  uint8_t count = (uint8_t) s.profiles.size();
  if (count > MAX_PROFILES)
    count = MAX_PROFILES;
  p.putUChar("pf_count", count);
  for (uint8_t i = 0; i < count; i++) {
    const MeterProfile &mp = s.profiles[i];
    String pfx = String("pf") + String(i) + "_";
    p.putString((pfx + "name").c_str(), mp.name);
    p.putUChar((pfx + "proto").c_str(), mp.protocol);
    p.putString((pfx + "addr").c_str(), mp.address);
    p.putUInt((pfx + "int").c_str(), mp.poll_interval_s);
    p.putBool((pfx + "scan").c_str(), mp.scan_all_channels);
    p.putInt((pfx + "freq").c_str(), mp.freq_offset_hz);
  }
  p.putUChar("pf_active", s.active_profile);
  p.end();
  return true;
}

void clearSettings() {
  Preferences p;
  if (p.begin("mirtek_cfg", false)) {
    p.clear();
    p.end();
  }
  if (p.begin("mirtek_ch", false)) {
    p.clear();
    p.end();
  }
  if (p.begin("nartis_nvs", false)) {
    p.clear();
    p.end();
  }
}
