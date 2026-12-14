#include "settings.h"

#include <Preferences.h>

static const char *NS = "mirtek_cfg";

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
  s.meter_address = (uint16_t) p.getUShort("meter_addr", 0);
  s.poll_interval_s = p.getUInt("poll_int", 300);
  s.scan_all_channels = p.getBool("scan_all", false);
  s.web_user = p.getString("web_user", "admin");
  s.web_pass = p.getString("web_pass", "mirtek1234");
  s.hostname = p.getString("hostname", "esp-mirtek");
  p.end();

  if (s.mqtt_port == 0)
    s.mqtt_port = 1883;
  if (s.mqtt_prefix.length() == 0)
    s.mqtt_prefix = "mirtek";
  if (s.poll_interval_s < 30)
    s.poll_interval_s = 300;
  if (s.hostname.length() == 0)
    s.hostname = "esp-mirtek";
  if (s.web_user.length() == 0)
    s.web_user = "admin";
  if (s.web_pass.length() == 0)
    s.web_pass = "mirtek1234";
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
  p.putUShort("meter_addr", s.meter_address);
  p.putUInt("poll_int", s.poll_interval_s);
  p.putBool("scan_all", s.scan_all_channels);
  p.putString("web_user", s.web_user);
  p.putString("web_pass", s.web_pass);
  p.putString("hostname", s.hostname);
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
}
