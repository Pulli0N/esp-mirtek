#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <ArduinoOTA.h>
#include <Update.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>

#include "settings.h"
#include "cc1101.h"
#include "poller.h"
#include "webui.h"
#include "logger.h"

static Settings settings;
static CC1101 radio;
static Poller poller(radio);
static WebServer server(80);
static WiFiClient mqttNet;
static PubSubClient mqtt(mqttNet);

static bool apMode = false;
static bool otaUploadOk = false;
static bool otaStarted = false;
static bool otaAuthFailed = false;
static bool mqttDirty = true;
static bool discoveryDone = false;
static uint32_t mqttNextAttempt = 0;
static uint32_t lastMqttRev = UINT32_MAX;
static uint32_t lastWifiCheck = 0;
static uint32_t restartAt = 0;

static String chipHex() {
  uint64_t mac = ESP.getEfuseMac();
  char buf[16];
  snprintf(buf, sizeof(buf), "%04X%04X", (uint16_t) (mac >> 32), (uint16_t) (mac & 0xFFFF));
  return String(buf);
}

static String nodeId() { return String("mirtek_") + chipHex(); }

static void addDeviceInfo(JsonObject dev) {
  dev["identifiers"].to<JsonArray>().add(nodeId());
  dev["name"] = settings.hostname;
  dev["manufacturer"] = "ESP Mirtek";
  dev["model"] = "ESP32 + CC1101";
  dev["sw_version"] = "1.0.0";
}

static void fillStatus(JsonObject o, const MeterData &d) {
  o["online"] = d.online;
  o["scanning"] = d.scanning;
  o["channel"] = d.channel;
  o["error"] = d.error;
  o["rssi"] = d.rssi;
  o["lqi"] = d.lqi;
  o["duration_ms"] = d.duration_ms;
  o["poll_count"] = d.poll_count;

  if (d.have_energy) {
    o["total_energy"] = d.total_energy;
    o["tariff1"] = d.tariff1;
    o["tariff2"] = d.tariff2;
  }
  if (d.have_instant) {
    o["active_power"] = d.active_power;
    o["reactive_power"] = d.reactive_power;
    o["frequency"] = d.frequency;
    o["cos_phi"] = d.cos_phi;
    o["voltage_l1"] = d.voltage[0];
    o["voltage_l2"] = d.voltage[1];
    o["voltage_l3"] = d.voltage[2];
    o["current_l1"] = d.current[0];
    o["current_l2"] = d.current[1];
    o["current_l3"] = d.current[2];
  }
  if (d.have_phases) {
    o["phase_power_l1"] = (double) d.ph_p[0];
    o["phase_power_l2"] = (double) d.ph_p[1];
    o["phase_power_l3"] = (double) d.ph_p[2];
    o["phase_reactive_power_l1"] = (double) d.ph_q[0];
    o["phase_reactive_power_l2"] = (double) d.ph_q[1];
    o["phase_reactive_power_l3"] = (double) d.ph_q[2];
    o["phase_cos_l1"] = (double) d.ph_cos[0] / 1000.0;
    o["phase_cos_l2"] = (double) d.ph_cos[1] / 1000.0;
    o["phase_cos_l3"] = (double) d.ph_cos[2] / 1000.0;
    o["meter_temperature"] = (double) d.temperature;
  }
  if (d.have_time) {
    o["meter_time"] = d.meter_time;
    char role[96];
    snprintf(role, sizeof(role), "0x%02X %s", (unsigned) d.role, roleName(d.role));
    o["meter_role"] = role;
  }
  if (d.have_config) {
    o["relay"] = d.relay_text;
    o["seal"] = d.seal_text;
  }
  if (d.have_info) {
    o["board_id"] = d.board_id;
    o["group"] = d.group;
    o["uptime"] = d.uptime;
    o["sleep_time"] = d.sleep_time;
    o["firmware_version"] = d.firmware_version;
    o["firmware_crc"] = d.firmware_crc;
    o["uart_modules"] = d.uart_modules;
    o["is_100a"] = (d.flags & 0x80) != 0;
    if (d.have_battery)
      o["battery_voltage"] = (double) d.battery_mv / 1000.0;
    char hw[24];
    snprintf(hw, sizeof(hw), "%u / %u", (unsigned) d.board_id, (unsigned) d.group);
    o["hardware"] = hw;
  }
}

static String statusJson() {
  MeterData d = poller.state();
  JsonDocument doc;
  JsonObject o = doc.to<JsonObject>();
  fillStatus(o, d);
  if (!settings.profiles.empty()) {
    const MeterProfile &ap = settings.profiles[settings.active_profile];
    o["profile"] = ap.name;
    o["protocol"] = ap.protocol;
  }
  String out;
  serializeJson(doc, out);
  return out;
}

// ---------------------------------------------------------------------------
// MQTT
// ---------------------------------------------------------------------------

struct DiscSensor {
  const char *key;
  const char *name;
  const char *unit;
  const char *device_class;
  const char *state_class;
  bool diagnostic;
};

static const DiscSensor DISC_SENSORS[] = {
    {"total_energy", "Сумма", "kWh", "energy", "total_increasing", false},
    {"tariff1", "Тариф 1", "kWh", "energy", "total_increasing", false},
    {"tariff2", "Тариф 2", "kWh", "energy", "total_increasing", false},
    {"active_power", "Активная мощность", "W", "power", "measurement", false},
    {"reactive_power", "Реактивная мощность", "var", "reactive_power", "measurement", false},
    {"frequency", "Частота", "Hz", "frequency", "measurement", false},
    {"cos_phi", "Cos φ", "", "power_factor", "measurement", false},
    {"voltage_l1", "Напряжение L1", "V", "voltage", "measurement", false},
    {"voltage_l2", "Напряжение L2", "V", "voltage", "measurement", false},
    {"voltage_l3", "Напряжение L3", "V", "voltage", "measurement", false},
    {"current_l1", "Ток L1", "A", "current", "measurement", false},
    {"current_l2", "Ток L2", "A", "current", "measurement", false},
    {"current_l3", "Ток L3", "A", "current", "measurement", false},
    {"phase_power_l1", "Мощность L1", "W", "power", "measurement", false},
    {"phase_power_l2", "Мощность L2", "W", "power", "measurement", false},
    {"phase_power_l3", "Мощность L3", "W", "power", "measurement", false},
    {"phase_reactive_power_l1", "Реактивная мощность L1", "var", "reactive_power", "measurement", false},
    {"phase_reactive_power_l2", "Реактивная мощность L2", "var", "reactive_power", "measurement", false},
    {"phase_reactive_power_l3", "Реактивная мощность L3", "var", "reactive_power", "measurement", false},
    {"phase_cos_l1", "Cos φ L1", "", "power_factor", "measurement", false},
    {"phase_cos_l2", "Cos φ L2", "", "power_factor", "measurement", false},
    {"phase_cos_l3", "Cos φ L3", "", "power_factor", "measurement", false},
    {"meter_temperature", "Температура счётчика", "°C", "temperature", "measurement", false},
    {"rssi", "RSSI", "dBm", "signal_strength", "measurement", true},
    {"lqi", "LQI", "", nullptr, "measurement", true},
    {"channel", "Канал (RF)", "", nullptr, "measurement", true},
    {"duration_ms", "Длительность опроса", "ms", "duration", "measurement", true},
    {"battery_voltage", "Напряжение батареи", "V", "voltage", "measurement", true},
    {"board_id", "Board ID", "", nullptr, "measurement", true},
    {"group", "Group", "", nullptr, "measurement", true},
    {"uptime", "Uptime", "s", "duration", "measurement", true},
    {"sleep_time", "Sleep time", "s", "duration", "measurement", true},
    {"meter_time", "Время счётчика", "", nullptr, nullptr, true},
    {"meter_role", "Тип счётчика", "", nullptr, nullptr, true},
    {"relay", "Реле", "", nullptr, nullptr, true},
    {"seal", "Пломбы", "", nullptr, nullptr, true},
    {"firmware_version", "Версия прошивки", "", nullptr, nullptr, true},
    {"firmware_crc", "CRC прошивки", "", nullptr, nullptr, true},
    {"uart_modules", "UART модули", "", nullptr, nullptr, true},
};

static void publishDiscovery() {
  if (!settings.mqtt_discovery || !mqtt.connected())
    return;

  const String prefix = settings.mqtt_prefix;
  const String stateTopic = prefix + "/state";
  const String availTopic = prefix + "/availability";
  const String node = nodeId();

  for (const auto &s : DISC_SENSORS) {
    JsonDocument doc;
    JsonObject o = doc.to<JsonObject>();
    o["name"] = s.name;
    o["unique_id"] = node + "_" + s.key;
    o["state_topic"] = stateTopic;
    o["availability_topic"] = availTopic;
    o["value_template"] = String("{{ value_json.") + s.key + " }}";
    if (s.unit != nullptr && s.unit[0] != '\0')
      o["unit_of_measurement"] = s.unit;
    if (s.device_class != nullptr)
      o["device_class"] = s.device_class;
    if (s.state_class != nullptr)
      o["state_class"] = s.state_class;
    if (s.diagnostic)
      o["entity_category"] = "diagnostic";
    addDeviceInfo(o["device"].to<JsonObject>());

    String topic = String("homeassistant/sensor/") + node + "/" + s.key + "/config";
    String payload;
    serializeJson(doc, payload);
    mqtt.publish(topic.c_str(), payload.c_str(), true);
  }

  {
    JsonDocument doc;
    JsonObject o = doc.to<JsonObject>();
    o["name"] = "Связь со счётчиком";
    o["unique_id"] = node + "_online";
    o["state_topic"] = stateTopic;
    o["availability_topic"] = availTopic;
    o["value_template"] = "{{ 'ON' if value_json.online else 'OFF' }}";
    o["device_class"] = "connectivity";
    addDeviceInfo(o["device"].to<JsonObject>());
    String payload;
    serializeJson(doc, payload);
    String topic = String("homeassistant/binary_sensor/") + node + "/online/config";
    mqtt.publish(topic.c_str(), payload.c_str(), true);
  }
  {
    JsonDocument doc;
    JsonObject o = doc.to<JsonObject>();
    o["name"] = "100A";
    o["unique_id"] = node + "_is_100a";
    o["state_topic"] = stateTopic;
    o["availability_topic"] = availTopic;
    o["value_template"] = "{{ 'ON' if value_json.is_100a else 'OFF' }}";
    o["entity_category"] = "diagnostic";
    addDeviceInfo(o["device"].to<JsonObject>());
    String payload;
    serializeJson(doc, payload);
    String topic = String("homeassistant/binary_sensor/") + node + "/is_100a/config";
    mqtt.publish(topic.c_str(), payload.c_str(), true);
  }
  discoveryDone = true;
}

static void publishMqttState() {
  if (!mqtt.connected())
    return;
  MeterData d = poller.state();
  JsonDocument doc;
  fillStatus(doc.to<JsonObject>(), d);
  String payload;
  serializeJson(doc, payload);
  String topic = settings.mqtt_prefix + "/state";
  mqtt.publish(topic.c_str(), payload.c_str(), true);
}

static bool mqttConnect() {
  if (settings.mqtt_host.length() == 0 || WiFi.status() != WL_CONNECTED)
    return false;

  mqtt.setServer(settings.mqtt_host.c_str(), settings.mqtt_port);
  mqtt.setBufferSize(2048);
  String clientId = String("esp-mirtek-") + chipHex();
  String availTopic = settings.mqtt_prefix + "/availability";
  const char *user = settings.mqtt_user.length() ? settings.mqtt_user.c_str() : nullptr;
  const char *pass = settings.mqtt_pass.length() ? settings.mqtt_pass.c_str() : nullptr;

  bool ok = mqtt.connect(clientId.c_str(), user, pass, availTopic.c_str(), 0, true, "offline");
  if (!ok) {
    logLine("MQTT: ошибка подключения, rc=%d", mqtt.state());
    return false;
  }
  logLine("MQTT: подключено к %s:%u", settings.mqtt_host.c_str(), settings.mqtt_port);
  mqtt.publish(availTopic.c_str(), "online", true);
  discoveryDone = false;
  publishDiscovery();
  lastMqttRev = UINT32_MAX;
  return true;
}

// ---------------------------------------------------------------------------
// Web API
// ---------------------------------------------------------------------------

static bool requireAuth() {
  if (server.authenticate(settings.web_user.c_str(), settings.web_pass.c_str()))
    return true;
  server.requestAuthentication();
  return false;
}

static void handleRoot() {
  if (!requireAuth())
    return;
  server.send_P(200, "text/html; charset=utf-8", INDEX_HTML);
}

static void handleStatus() {
  if (!requireAuth())
    return;
  server.send(200, "application/json", statusJson());
}

static void handleLogs() {
  if (!requireAuth())
    return;
  server.send(200, "application/json", logsJson(150));
}

static bool isDigitsLen(const String &s, size_t max_len, size_t exact_len = 0) {
  if (exact_len > 0) {
    if (s.length() != exact_len)
      return false;
  } else if (s.length() == 0 || s.length() > max_len) {
    return false;
  }
  for (size_t i = 0; i < s.length(); i++) {
    if (s[i] < '0' || s[i] > '9')
      return false;
  }
  return true;
}

static void handleGetProfiles() {
  if (!requireAuth())
    return;
  JsonDocument doc;
  JsonObject root = doc.to<JsonObject>();
  root["active"] = settings.active_profile;
  JsonArray arr = root["profiles"].to<JsonArray>();
  for (const MeterProfile &mp : settings.profiles) {
    JsonObject p = arr.add<JsonObject>();
    p["name"] = mp.name;
    p["protocol"] = mp.protocol;
    p["address"] = mp.address;
    p["poll_interval_s"] = mp.poll_interval_s;
    p["scan_all_channels"] = mp.scan_all_channels;
    p["freq_offset_hz"] = mp.freq_offset_hz;
  }
  String out;
  serializeJson(doc, out);
  server.send(200, "application/json", out);
}

static void handlePostProfiles() {
  if (!requireAuth())
    return;
  if (!server.hasArg("plain")) {
    server.send(400, "application/json", "{\"ok\":false,\"error\":\"no body\"}");
    return;
  }
  JsonDocument doc;
  if (deserializeJson(doc, server.arg("plain"))) {
    server.send(400, "application/json", "{\"ok\":false,\"error\":\"bad json\"}");
    return;
  }
  String action = doc["action"] | "";
  Settings next = settings;

  if (action == "select") {
    int idx = doc["index"] | -1;
    if (idx < 0 || (size_t) idx >= next.profiles.size()) {
      server.send(400, "application/json", "{\"ok\":false,\"error\":\"index\"}");
      return;
    }
    next.active_profile = (uint8_t) idx;
  } else if (action == "add") {
    if (next.profiles.size() >= MAX_PROFILES) {
      server.send(400, "application/json", "{\"ok\":false,\"error\":\"limit\"}");
      return;
    }
    MeterProfile mp;
    mp.name = String("Счётчик ") + String((unsigned) (next.profiles.size() + 1));
    mp.protocol = METER_PROTO_MIRTEK;
    mp.address = "";
    mp.poll_interval_s = 300;
    mp.scan_all_channels = false;
    next.profiles.push_back(mp);
    next.active_profile = (uint8_t) (next.profiles.size() - 1);
  } else if (action == "delete") {
    int idx = doc["index"] | -1;
    if (idx < 0 || (size_t) idx >= next.profiles.size() || next.profiles.size() <= 1) {
      server.send(400, "application/json", "{\"ok\":false,\"error\":\"index\"}");
      return;
    }
    next.profiles.erase(next.profiles.begin() + idx);
    if (next.active_profile >= next.profiles.size())
      next.active_profile = (uint8_t) (next.profiles.size() - 1);
  } else {
    server.send(400, "application/json", "{\"ok\":false,\"error\":\"action\"}");
    return;
  }

  settings = next;
  saveSettings(settings);
  const MeterProfile &ap = settings.profiles[settings.active_profile];
  poller.applyProfile(ap);
  logLine("профиль: «%s», %s, интервал %lu с", ap.name.c_str(),
          ap.protocol == METER_PROTO_MIRTEK ? "Миртек" : (ap.protocol == METER_PROTO_NARTIS_RF433 ? "Нартис RF433" : "Нартис RF433-2"),
          (unsigned long) ap.poll_interval_s);
  JsonDocument resp;
  resp["ok"] = true;
  resp["active"] = settings.active_profile;
  String out;
  serializeJson(resp, out);
  server.send(200, "application/json", out);
}

static void handleGetConfig() {
  if (!requireAuth())
    return;
  JsonDocument doc;
  JsonObject o = doc.to<JsonObject>();
  const MeterProfile &ap = settings.profiles[settings.active_profile];
  o["wifi_ssid"] = settings.wifi_ssid;
  o["wifi_pass_set"] = settings.wifi_pass.length() > 0;
  o["profile_name"] = ap.name;
  o["protocol"] = ap.protocol;
  o["meter_address"] = ap.address;
  o["poll_interval_s"] = ap.poll_interval_s;
  o["scan_all_channels"] = ap.scan_all_channels;
  o["freq_offset_hz"] = ap.freq_offset_hz;
  o["mqtt_host"] = settings.mqtt_host;
  o["mqtt_port"] = settings.mqtt_port;
  o["mqtt_user"] = settings.mqtt_user;
  o["mqtt_pass_set"] = settings.mqtt_pass.length() > 0;
  o["mqtt_prefix"] = settings.mqtt_prefix;
  o["mqtt_discovery"] = settings.mqtt_discovery;
  o["web_user"] = settings.web_user;
  o["web_pass_set"] = settings.web_pass.length() > 0;
  o["hostname"] = settings.hostname;
  String out;
  serializeJson(doc, out);
  server.send(200, "application/json", out);
}

static void handlePostConfig() {
  if (!requireAuth())
    return;
  if (!server.hasArg("plain")) {
    server.send(400, "application/json", "{\"ok\":false,\"error\":\"no body\"}");
    return;
  }
  JsonDocument doc;
  if (deserializeJson(doc, server.arg("plain"))) {
    server.send(400, "application/json", "{\"ok\":false,\"error\":\"bad json\"}");
    return;
  }

  Settings next = settings;
  bool wifiChanged = false;

  if (doc["wifi_ssid"].is<const char *>()) {
    String v = doc["wifi_ssid"].as<String>();
    if (v != next.wifi_ssid) {
      next.wifi_ssid = v;
      wifiChanged = true;
    }
  }
  if (doc["wifi_pass"].is<const char *>() && strlen(doc["wifi_pass"])) {
    next.wifi_pass = doc["wifi_pass"].as<String>();
    wifiChanged = true;
  }
  MeterProfile pf = next.profiles[next.active_profile];
  if (doc["profile_name"].is<const char *>()) {
    String n = doc["profile_name"].as<String>();
    if (n.length() > 0 && n.length() <= 32)
      pf.name = n;
  }
  if (doc["protocol"].is<long>()) {
    long pr = doc["protocol"].as<long>();
    if (pr < 0 || pr > 2) {
      server.send(400, "application/json", "{\"ok\":false,\"error\":\"protocol\"}");
      return;
    }
    pf.protocol = (uint8_t) pr;
  }
  if (doc["meter_address"].is<const char *>()) {
    pf.address = doc["meter_address"].as<String>();
    pf.address.trim();
  } else if (doc["meter_address"].is<long>()) {
    pf.address = String(doc["meter_address"].as<long>());
  }
  if (doc["poll_interval_s"].is<long>()) {
    long iv = doc["poll_interval_s"].as<long>();
    if (iv < 10 || iv > 86400) {
      server.send(400, "application/json", "{\"ok\":false,\"error\":\"poll_interval_s\"}");
      return;
    }
    pf.poll_interval_s = (uint32_t) iv;
  }
  if (doc["scan_all_channels"].is<bool>())
    pf.scan_all_channels = doc["scan_all_channels"].as<bool>();
  if (doc["freq_offset_hz"].is<long>()) {
    long fo = doc["freq_offset_hz"].as<long>();
    if (fo < -200000 || fo > 200000) {
      server.send(400, "application/json", "{\"ok\":false,\"error\":\"freq_offset_hz\"}");
      return;
    }
    pf.freq_offset_hz = (int32_t) fo;
  }

  if (pf.address.length() > 0) {
    if (pf.protocol == METER_PROTO_MIRTEK) {
      if (!isDigitsLen(pf.address, 5) || pf.address.toInt() <= 0 || pf.address.toInt() > 65000) {
        server.send(400, "application/json", "{\"ok\":false,\"error\":\"нужен номер Миртек 1..65000\"}");
        return;
      }
    } else {
      if (!isDigitsLen(pf.address, 12, 12)) {
        server.send(400, "application/json", "{\"ok\":false,\"error\":\"нужен 12-значный номер счётчика\"}");
        return;
      }
    }
  }
  next.profiles[next.active_profile] = pf;
  if (doc["mqtt_host"].is<const char *>())
    next.mqtt_host = doc["mqtt_host"].as<String>();
  if (doc["mqtt_port"].is<long>()) {
    long p = doc["mqtt_port"].as<long>();
    if (p >= 1 && p <= 65535)
      next.mqtt_port = (uint16_t) p;
  }
  if (doc["mqtt_user"].is<const char *>())
    next.mqtt_user = doc["mqtt_user"].as<String>();
  if (doc["mqtt_pass"].is<const char *>() && strlen(doc["mqtt_pass"]))
    next.mqtt_pass = doc["mqtt_pass"].as<String>();
  if (doc["mqtt_prefix"].is<const char *>())
    next.mqtt_prefix = doc["mqtt_prefix"].as<String>();
  if (doc["mqtt_discovery"].is<bool>())
    next.mqtt_discovery = doc["mqtt_discovery"].as<bool>();
  bool authChanged = false;
  if (doc["web_user"].is<const char *>()) {
    String u = doc["web_user"].as<String>();
    if (u.length() > 0 && u.length() <= 32) {
      if (u != next.web_user)
        authChanged = true;
      next.web_user = u;
    }
  }
  if (doc["web_pass"].is<const char *>() && strlen(doc["web_pass"])) {
    next.web_pass = doc["web_pass"].as<String>();
    authChanged = true;
  }
  if (doc["hostname"].is<const char *>()) {
    String h = doc["hostname"].as<String>();
    if (h.length() > 0 && h.length() <= 32)
      next.hostname = h;
  }
  if (next.mqtt_port == 0)
    next.mqtt_port = 1883;
  if (next.mqtt_prefix.length() == 0)
    next.mqtt_prefix = "mirtek";

  bool mqttChanged = next.mqtt_host != settings.mqtt_host || next.mqtt_port != settings.mqtt_port ||
                     next.mqtt_user != settings.mqtt_user || next.mqtt_pass != settings.mqtt_pass ||
                     next.mqtt_prefix != settings.mqtt_prefix || next.mqtt_discovery != settings.mqtt_discovery;
  const MeterProfile &old_pf = settings.profiles[settings.active_profile];
  bool profileChanged = pf.name != old_pf.name || pf.protocol != old_pf.protocol ||
                        pf.address != old_pf.address || pf.poll_interval_s != old_pf.poll_interval_s ||
                        pf.scan_all_channels != old_pf.scan_all_channels ||
                        pf.freq_offset_hz != old_pf.freq_offset_hz;

  settings = next;
  saveSettings(settings);
  if (profileChanged)
    poller.applyProfile(settings.profiles[settings.active_profile]);
  logLine("настройки сохранены: профиль «%s», счётчик %s, интервал %lu с, все каналы %s, MQTT %s",
          pf.name.c_str(), pf.address.length() ? "задан" : "не задан", (unsigned long) pf.poll_interval_s,
          pf.scan_all_channels ? "да" : "нет", settings.mqtt_host.length() ? "да" : "нет");
  if (mqttChanged) {
    mqtt.disconnect();
    mqttDirty = true;
    mqttNextAttempt = 0;
    discoveryDone = false;
  }

  JsonDocument resp;
  resp["ok"] = true;
  resp["reboot_required"] = wifiChanged || apMode;
  resp["auth_changed"] = authChanged;
  String out;
  serializeJson(resp, out);
  server.send(200, "application/json", out);
}

static void handlePollNow() {
  if (!requireAuth())
    return;
  logLine("кнопка: опрос счётчика");
  poller.requestPoll();
  server.send(200, "application/json", "{\"ok\":true}");
}

static void handleScanNow() {
  if (!requireAuth())
    return;
  logLine("кнопка: поиск канала");
  poller.requestScan();
  server.send(200, "application/json", "{\"ok\":true}");
}

static void handleRestart() {
  if (!requireAuth())
    return;
  server.send(200, "application/json", "{\"ok\":true}");
  restartAt = millis() + 400;
}

static void handleReset() {
  if (!requireAuth())
    return;
  clearSettings();
  logLine("сброс настроек — перезагрузка");
  server.send(200, "application/json", "{\"ok\":true}");
  restartAt = millis() + 500;
}

static void handleOtaUpload() {
  HTTPUpload &up = server.upload();
  if (up.status == UPLOAD_FILE_START) {
    otaAuthFailed = false;
    if (!server.authenticate(settings.web_user.c_str(), settings.web_pass.c_str())) {
      otaAuthFailed = true;
      return;
    }
    otaUploadOk = false;
    otaStarted = false;
    if (!up.filename.length())
      return;
    otaStarted = Update.begin(UPDATE_SIZE_UNKNOWN);
    logLine("OTA: старт загрузки");
    if (!otaStarted)
      logLine("OTA: begin failed: %s", Update.errorString());
  } else if (otaAuthFailed) {
    return;
  } else if (up.status == UPLOAD_FILE_WRITE) {
    if (otaStarted && Update.write(up.buf, up.currentSize) != up.currentSize) {
      logLine("OTA: write failed: %s", Update.errorString());
      otaStarted = false;
    }
  } else if (up.status == UPLOAD_FILE_END) {
    if (otaStarted && Update.end(true)) {
      otaUploadOk = true;
      logLine("OTA: прошивка принята");
    } else if (otaStarted) {
      logLine("OTA: end failed: %s", Update.errorString());
    }
  } else if (up.status == UPLOAD_FILE_ABORTED) {
    Update.abort();
    otaStarted = false;
  }
}

static void handleOtaDone() {
  if (otaAuthFailed) {
    server.requestAuthentication();
    return;
  }
  if (otaUploadOk) {
    server.send(200, "text/plain; charset=utf-8", "Прошивка загружена, перезагрузка…");
    restartAt = millis() + 500;
  } else {
    server.send(500, "text/plain; charset=utf-8", "Ошибка загрузки прошивки");
  }
}

// ---------------------------------------------------------------------------
// Setup / loop
// ---------------------------------------------------------------------------

static bool connectWifi() {
  if (settings.wifi_ssid.length() == 0)
    return false;
  WiFi.mode(WIFI_STA);
  WiFi.setHostname(settings.hostname.c_str());
  WiFi.begin(settings.wifi_ssid.c_str(), settings.wifi_pass.c_str());
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 15000) {
    delay(200);
    Serial.print(".");
  }
  Serial.println();
  if (WiFi.status() == WL_CONNECTED) {
    logLine("Wi-Fi: %s, IP %s", settings.wifi_ssid.c_str(), WiFi.localIP().toString().c_str());
    return true;
  }
  return false;
}

static void startAp() {
  apMode = true;
  String ssid = String("Mirtek-ESP-") + chipHex().substring(2);
  WiFi.mode(WIFI_AP);
  WiFi.softAP(ssid.c_str(), "mirtek1234");
  logLine("AP: %s / mirtek1234, IP %s", ssid.c_str(), WiFi.softAPIP().toString().c_str());
}

void setup() {
  Serial.begin(115200);
  delay(200);
  logInit();
  logLine("ESP Mirtek start");

  settings = loadSettings();

  if (connectWifi()) {
    if (MDNS.begin(settings.hostname.c_str()))
      MDNS.addService("http", "tcp", 80);
  } else {
    startAp();
  }

  const MeterProfile &ap = settings.profiles[settings.active_profile];
  logLine("профилей: %u, активный: «%s», протокол %u", (unsigned) settings.profiles.size(), ap.name.c_str(),
          (unsigned) ap.protocol);
  if (!poller.begin(ap))
    logLine("не удалось запустить задачу опроса");

  server.on("/", HTTP_GET, handleRoot);
  server.on("/api/status", HTTP_GET, handleStatus);
  server.on("/api/logs", HTTP_GET, handleLogs);
  server.on("/api/profiles", HTTP_GET, handleGetProfiles);
  server.on("/api/profiles", HTTP_POST, handlePostProfiles);
  server.on("/api/config", HTTP_GET, handleGetConfig);
  server.on("/api/config", HTTP_POST, handlePostConfig);
  server.on("/api/poll", HTTP_POST, handlePollNow);
  server.on("/api/scan", HTTP_POST, handleScanNow);
  server.on("/api/restart", HTTP_POST, handleRestart);
  server.on("/api/reset", HTTP_POST, handleReset);
  server.on("/api/ota", HTTP_POST, handleOtaDone, handleOtaUpload);
  server.begin();

  ArduinoOTA.setHostname(settings.hostname.c_str());
  ArduinoOTA.begin();
}

void loop() {
  if (restartAt != 0 && (int32_t) (millis() - restartAt) >= 0) {
    delay(100);
    ESP.restart();
  }

  server.handleClient();
  ArduinoOTA.handle();

  if (!apMode && settings.wifi_ssid.length() > 0 && WiFi.status() != WL_CONNECTED) {
    if (millis() - lastWifiCheck > 15000) {
      lastWifiCheck = millis();
      Serial.println("Wi-Fi: переподключение…");
      WiFi.reconnect();
    }
  }

  if (WiFi.status() == WL_CONNECTED && settings.mqtt_host.length() > 0) {
    if (!mqtt.connected()) {
      if ((int32_t) (millis() - mqttNextAttempt) >= 0) {
        if (!mqttConnect())
          mqttNextAttempt = millis() + 5000;
        else
          mqttDirty = false;
      }
    } else {
      mqtt.loop();
      if (!discoveryDone)
        publishDiscovery();
      uint32_t rev = poller.revision();
      if (rev != lastMqttRev) {
        lastMqttRev = rev;
        publishMqttState();
      }
    }
  }

  delay(10);
}
