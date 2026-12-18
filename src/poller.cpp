#include "poller.h"
#include "logger.h"

#include <Preferences.h>
#include <cmath>
#include <cstring>
#include <functional>
#include <vector>

#include "nartis/rf433/cc1101_hal.h"
#include "nartis/rf433/nartis_rf_meter.h"
#include "nartis/rf433_2/cc1101_hal.h"
#include "nartis/rf433_2/nartis_rf_2_meter.h"

/* Сетка каналов Миртек: каналы родного пульта +/-1. */
static const uint8_t SCAN_CH[] = {
    12, 13, 14, 20, 21, 22, 27, 28, 29,
    103, 104, 105, 115, 116, 117, 134, 135, 136,
    149, 150, 151, 173, 174, 175, 189, 190, 191,
    206, 207, 208, 228, 229, 230, 231, 232, 233,
    235, 236, 237, 241, 242, 243, 245, 246, 247,
};
static const uint8_t SCAN_CH_COUNT = sizeof(SCAN_CH) / sizeof(SCAN_CH[0]);

static const uint32_t PROBE_TIMEOUT_MS = 250;
static const uint32_t RESPONSE_TIMEOUT_MS = 500;
static const uint32_t POLL_GAP_MS = 200;
static const uint8_t POLL_ATTEMPTS = 3;

// Пины bit-bang SPI для драйверов Нартис (те же, что у Mirtek).
static esphome::InternalGPIOPin g_pin_sclk(18);
static esphome::InternalGPIOPin g_pin_miso(19);
static esphome::InternalGPIOPin g_pin_mosi(23);
static esphome::InternalGPIOPin g_pin_cs(5);

static const char *protocolName(uint8_t p) {
  switch (p) {
    case METER_PROTO_NARTIS_RF433: return "Нартис RF433";
    case METER_PROTO_NARTIS_RF433_2: return "Нартис RF433-2";
    default: return "Миртек";
  }
}

static bool isDigits(const String &s, size_t len) {
  if (s.length() != len)
    return false;
  for (size_t i = 0; i < len; i++) {
    if (s[i] < '0' || s[i] > '9')
      return false;
  }
  return true;
}

struct NartisRuntime {
  uint8_t protocol;
  String address;
  bool ready{false};
  bool cycle_active{false};
  uint32_t cycle_start_ms{0};
  uint32_t next_poll_ms{0};
  bool got_any{false};
  bool outcome_ok{false};
  MeterData data;
  String config_error;

  // RF433-1
  esphome::nartis_rf_meter::Cc1101Hal *hal1{nullptr};
  esphome::nartis_rf_meter::NartisRfMeterComponent *comp1{nullptr};
  std::vector<esphome::sensor::Sensor *> sensors1;
  esphome::text_sensor::TextSensor text_time1;

  // RF433-2
  esphome::nartis_rf_2_meter::Cc1101Hal *hal2{nullptr};
  esphome::nartis_rf_2_meter::NartisRf2MeterComponent *comp2{nullptr};
  std::vector<esphome::sensor::Sensor *> sensors2;
  std::vector<esphome::text_sensor::TextSensor *> texts2;
  esphome::sensor::Sensor rssi2;
  esphome::binary_sensor::BinarySensor ok2;

  int32_t freq_offset_hz{0};

  NartisRuntime(uint8_t proto, const String &addr, int32_t freq_off)
      : protocol(proto), address(addr), freq_offset_hz(freq_off) {}
  ~NartisRuntime() {
    for (auto *s : sensors1)
      delete s;
    for (auto *s : sensors2)
      delete s;
    for (auto *t : texts2)
      delete t;
    delete comp1;
    delete hal1;
    delete comp2;
    delete hal2;
  }

  uint8_t channel() const {
    if (protocol == METER_PROTO_NARTIS_RF433 && comp1 != nullptr)
      return comp1->active_channel();
    return 0;
  }

  bool v_set[3]{false, false, false};
  bool i_set[3]{false, false, false};

  void onTotal(float v) { data.total_energy = v; data.have_energy = true; got_any = true; }
  void onT1(float v) { data.tariff1 = v; data.have_energy = true; got_any = true; }
  void onT2(float v) { data.tariff2 = v; data.have_energy = true; got_any = true; }
  void onVoltage(int i, float v) {
    data.voltage[i] = v;
    v_set[i] = true;
    data.have_instant = true;
    got_any = true;
  }
  void onCurrent(int i, float v) {
    data.current[i] = v;
    i_set[i] = true;
    data.have_instant = true;
    got_any = true;
  }
  void onGenericVoltage(float v) {
    if (!v_set[0])
      onVoltage(0, v);
  }
  void onGenericCurrent(float v) {
    if (!i_set[0])
      onCurrent(0, v);
  }
  void onActivePower(float v) { data.active_power = v; data.have_instant = true; got_any = true; }
  void onReactivePower(float v) { data.reactive_power = v; data.have_instant = true; got_any = true; }
  void onFrequency(float v) { data.frequency = v; data.have_instant = true; got_any = true; }
  void onCos(float v) { data.cos_phi = v; data.have_instant = true; got_any = true; }
  void onPhaseP(int i, float v) { data.ph_p[i] = (int32_t) lroundf(v); data.have_phases = true; got_any = true; }
  void onPhaseQ(int i, float v) { data.ph_q[i] = (int32_t) lroundf(v); data.have_phases = true; got_any = true; }
  void onPhaseCos(int i, float v) { data.ph_cos[i] = (int32_t) lroundf(v * 1000.0f); data.have_phases = true; got_any = true; }
  void onTemperature(float v) { data.temperature = (int32_t) lroundf(v); data.have_phases = true; got_any = true; }
  void onTime(const std::string &s) { data.meter_time = s.c_str(); data.have_time = true; got_any = true; }
  void onRssi(float v) { data.rssi = (int) lroundf(v); }
  void onOutcome(bool ok) { outcome_ok = ok; if (ok) got_any = true; }

  esphome::sensor::Sensor *add1(const uint8_t ob[6], const char *name, std::function<void(float)> cb) {
    auto *s = new esphome::sensor::Sensor();
    s->name_ = name;
    s->callback = std::move(cb);
    sensors1.push_back(s);
    esphome::nartis_rf_meter::ObisCode oc{};
    memcpy(oc.bytes, ob, 6);
    comp1->register_sensor(s, oc, 3, 2);
    return s;
  }

  template<typename F> void add2(uint8_t tag, const char *name, F cb) {
    auto *s = new esphome::sensor::Sensor();
    s->name_ = name;
    s->callback = cb;
    sensors2.push_back(s);
    comp2->register_sensor(s, tag, esphome::nartis_rf_2_meter::StatusField::STATUS_FIELD_NONE, 0);
  }

  bool start() {
    if (!isDigits(address, 12)) {
      config_error = "нужен 12-значный номер счётчика";
      logLine("%s: %s", protocolName(protocol), config_error.c_str());
      return false;
    }
    if (protocol == METER_PROTO_NARTIS_RF433) {
      hal1 = new esphome::nartis_rf_meter::Cc1101Hal();
      hal1->set_pins(&g_pin_sclk, &g_pin_miso, &g_pin_mosi, &g_pin_cs, nullptr);
      hal1->set_freq_offset_hz(freq_offset_hz);
      comp1 = new esphome::nartis_rf_meter::NartisRfMeterComponent();
      comp1->set_radio(hal1);
      comp1->set_meter_serial(address.c_str());
      comp1->set_batch_size(10);

      static const uint8_t OB_TOTAL[6] = {1, 0, 1, 8, 0, 255};
      static const uint8_t OB_T1[6] = {1, 0, 1, 8, 1, 255};
      static const uint8_t OB_T2[6] = {1, 0, 1, 8, 2, 255};
      static const uint8_t OB_UL1[6] = {1, 0, 32, 7, 0, 255};
      static const uint8_t OB_UL2[6] = {1, 0, 52, 7, 0, 255};
      static const uint8_t OB_UL3[6] = {1, 0, 72, 7, 0, 255};
      static const uint8_t OB_IL1[6] = {1, 0, 31, 7, 0, 255};
      static const uint8_t OB_IL2[6] = {1, 0, 51, 7, 0, 255};
      static const uint8_t OB_IL3[6] = {1, 0, 71, 7, 0, 255};
      static const uint8_t OB_PT[6] = {1, 0, 1, 7, 0, 255};
      static const uint8_t OB_PL1[6] = {1, 0, 21, 7, 0, 255};
      static const uint8_t OB_PL2[6] = {1, 0, 41, 7, 0, 255};
      static const uint8_t OB_PL3[6] = {1, 0, 61, 7, 0, 255};
      static const uint8_t OB_QT[6] = {1, 0, 3, 7, 0, 255};
      static const uint8_t OB_QL1[6] = {1, 0, 23, 7, 0, 255};
      static const uint8_t OB_QL2[6] = {1, 0, 43, 7, 0, 255};
      static const uint8_t OB_QL3[6] = {1, 0, 63, 7, 0, 255};
      static const uint8_t OB_FREQ[6] = {1, 0, 14, 7, 0, 255};
      static const uint8_t OB_COS[6] = {1, 0, 13, 7, 0, 255};
      static const uint8_t OB_TEMP[6] = {0, 0, 96, 9, 0, 255};
      static const uint8_t OB_U_GEN[6] = {1, 0, 12, 7, 0, 255};
      static const uint8_t OB_I_GEN[6] = {1, 0, 11, 7, 0, 255};

      add1(OB_TOTAL, "Сумма", [this](float v) { onTotal(v * 0.001f); });
      add1(OB_T1, "Т1", [this](float v) { onT1(v * 0.001f); });
      add1(OB_T2, "Т2", [this](float v) { onT2(v * 0.001f); });
      add1(OB_UL1, "U L1", [this](float v) { onVoltage(0, v * 0.1f); });
      add1(OB_UL2, "U L2", [this](float v) { onVoltage(1, v * 0.1f); });
      add1(OB_UL3, "U L3", [this](float v) { onVoltage(2, v * 0.1f); });
      add1(OB_IL1, "I L1", [this](float v) { onCurrent(0, v * 0.001f); });
      add1(OB_IL2, "I L2", [this](float v) { onCurrent(1, v * 0.001f); });
      add1(OB_IL3, "I L3", [this](float v) { onCurrent(2, v * 0.001f); });
      add1(OB_PT, "P", [this](float v) { onActivePower(v); });
      add1(OB_PL1, "P L1", [this](float v) { onPhaseP(0, v); });
      add1(OB_PL2, "P L2", [this](float v) { onPhaseP(1, v); });
      add1(OB_PL3, "P L3", [this](float v) { onPhaseP(2, v); });
      add1(OB_QT, "Q", [this](float v) { onReactivePower(v); });
      add1(OB_QL1, "Q L1", [this](float v) { onPhaseQ(0, v); });
      add1(OB_QL2, "Q L2", [this](float v) { onPhaseQ(1, v); });
      add1(OB_QL3, "Q L3", [this](float v) { onPhaseQ(2, v); });
      add1(OB_FREQ, "Частота", [this](float v) { onFrequency(v * 0.01f); });
      add1(OB_COS, "cos φ", [this](float v) { onCos(v * 0.001f); });
      add1(OB_TEMP, "Температура", [this](float v) { onTemperature(v * 0.1f); });
      add1(OB_U_GEN, "U (1ф)", [this](float v) { onGenericVoltage(v * 0.1f); });
      add1(OB_I_GEN, "I (1ф)", [this](float v) { onGenericCurrent(v * 0.001f); });

      text_time1.name_ = "Время счётчика";
      text_time1.callback = [this](const std::string &s) { onTime(s); };
      esphome::nartis_rf_meter::ObisCode ob_time{{0, 0, 1, 0, 0, 255}};
      comp1->register_text_sensor(&text_time1, ob_time, 8, 2);

      comp1->setup();
      ready = !comp1->is_failed() && comp1->is_ready();
      if (!ready && config_error.length() == 0)
        config_error = "радио не инициализировано";
    } else {
      hal2 = new esphome::nartis_rf_2_meter::Cc1101Hal();
      hal2->set_pins(&g_pin_sclk, &g_pin_miso, &g_pin_mosi, &g_pin_cs, nullptr);
      if (freq_offset_hz != 0)
        hal2->set_rx_offset_hz(freq_offset_hz);
      comp2 = new esphome::nartis_rf_2_meter::NartisRf2MeterComponent();
      comp2->set_radio(hal2);
      comp2->set_address(address.c_str());
      comp2->set_frequency_override(0);
      comp2->set_sources(false, true, true, true);
      comp2->set_request_gap_ms(300);
      comp2->set_rf_rx_timeout_ms(1800);
      comp2->set_rf_retries(2);

      add2(0x00, "Сумма", [this](float v) { onTotal(v); });
      add2(0x01, "Т1", [this](float v) { onT1(v); });
      add2(0x02, "Т2", [this](float v) { onT2(v); });
      add2(0x15, "U L1", [this](float v) { onVoltage(0, v); });
      add2(0x16, "U L2", [this](float v) { onVoltage(1, v); });
      add2(0x17, "U L3", [this](float v) { onVoltage(2, v); });
      add2(0x1C, "I L1", [this](float v) { onCurrent(0, v); });
      add2(0x1D, "I L2", [this](float v) { onCurrent(1, v); });
      add2(0x1E, "I L3", [this](float v) { onCurrent(2, v); });
      add2(0x14, "U (1ф)", [this](float v) { onGenericVoltage(v); });
      add2(0x1B, "I (1ф)", [this](float v) { onGenericCurrent(v); });
      add2(0x20, "P", [this](float v) { onActivePower(v); });
      add2(0x21, "P L1", [this](float v) { onPhaseP(0, v); });
      add2(0x22, "P L2", [this](float v) { onPhaseP(1, v); });
      add2(0x23, "P L3", [this](float v) { onPhaseP(2, v); });
      add2(0x24, "Q", [this](float v) { onReactivePower(v); });
      add2(0x25, "Q L1", [this](float v) { onPhaseQ(0, v); });
      add2(0x26, "Q L2", [this](float v) { onPhaseQ(1, v); });
      add2(0x27, "Q L3", [this](float v) { onPhaseQ(2, v); });
      add2(0x28, "Частота", [this](float v) { onFrequency(v); });
      add2(0x2A, "Температура", [this](float v) { onTemperature(v); });

      auto *ts = new esphome::text_sensor::TextSensor();
      ts->name_ = "Время счётчика";
      ts->callback = [this](const std::string &s) { onTime(s); };
      texts2.push_back(ts);
      comp2->register_text_sensor(ts, 0x29, esphome::nartis_rf_2_meter::StatusField::STATUS_FIELD_NONE, 0);

      rssi2.name_ = "RSSI";
      rssi2.callback = [this](float v) { onRssi(v); };
      comp2->set_rssi_sensor(&rssi2);

      ok2.name_ = "Last read OK";
      ok2.callback = [this](bool ok) { onOutcome(ok); };
      comp2->set_last_read_ok_binary_sensor(&ok2);

      comp2->setup();
      ready = !comp2->is_failed();
      if (!ready && config_error.length() == 0)
        config_error = "радио не инициализировано";
    }
    return ready;
  }

  void resetForCycle() {
    data = MeterData{};
    data.channel = channel();
    got_any = false;
    outcome_ok = false;
    for (int i = 0; i < 3; i++) {
      v_set[i] = false;
      i_set[i] = false;
    }
  }

  bool startCycle() {
    if (!ready)
      return false;
    resetForCycle();
    cycle_start_ms = millis();
    cycle_active = true;
    if (protocol == METER_PROTO_NARTIS_RF433)
      comp1->update();
    else
      comp2->update();
    return true;
  }

  void loop() {
    if (protocol == METER_PROTO_NARTIS_RF433) {
      if (comp1 != nullptr)
        comp1->loop();
    } else {
      if (comp2 != nullptr)
        comp2->loop();
    }
  }

  bool isBusy() const {
    if (protocol == METER_PROTO_NARTIS_RF433)
      return comp1 != nullptr && comp1->is_busy();
    return comp2 != nullptr && comp2->is_busy();
  }

  void requestRepair() {
    if (protocol == METER_PROTO_NARTIS_RF433 && comp1 != nullptr)
      comp1->request_repair();
  }

  MeterData finishCycle() {
    cycle_active = false;
    data.channel = channel();
    bool ok = (protocol == METER_PROTO_NARTIS_RF433) ? got_any : outcome_ok;
    data.online = ok;
    if (ok)
      data.error = "OK";
    else
      data.error = got_any ? "неполный ответ" : "нет ответа";
    data.scanning = false;
    data.duration_ms = millis() - cycle_start_ms;
    data.lqi = 0;
    if (data.rssi == 0 && protocol == METER_PROTO_NARTIS_RF433_2)
      data.rssi = 0;
    logLine("опрос %s: %s, канал %u, %lu мс", protocolName(protocol), data.error.c_str(), data.channel,
            (unsigned long) data.duration_ms);
    return data;
  }
};

Poller::Poller(CC1101 &radio) : radio_(radio) {}

uint8_t Poller::channelAt(uint8_t idx) const {
  return scan_all_ ? idx : SCAN_CH[idx % SCAN_CH_COUNT];
}

uint16_t Poller::channelCount() const {
  return scan_all_ ? 256 : SCAN_CH_COUNT;
}

bool Poller::begin(const MeterProfile &profile) {
  mutex_ = xSemaphoreCreateMutex();
  cfg_mutex_ = xSemaphoreCreateMutex();
  if (mutex_ == nullptr || cfg_mutex_ == nullptr)
    return false;
  pending_pf_ = profile;
  profile_changed_ = true;
  BaseType_t ok = xTaskCreatePinnedToCore(taskTrampoline, "mirtek_poll", 12288, this, 1, &task_, 1);
  return ok == pdPASS;
}

void Poller::applyProfile(const MeterProfile &profile) {
  if (cfg_mutex_ != nullptr)
    xSemaphoreTake(cfg_mutex_, portMAX_DELAY);
  pending_pf_ = profile;
  profile_changed_ = true;
  if (cfg_mutex_ != nullptr)
    xSemaphoreGive(cfg_mutex_);
  if (task_ != nullptr)
    xTaskNotifyGive(task_);
}

void Poller::requestPoll() {
  want_poll_ = true;
  if (task_ != nullptr)
    xTaskNotifyGive(task_);
}

void Poller::requestScan() {
  want_scan_ = true;
  if (task_ != nullptr)
    xTaskNotifyGive(task_);
}

MeterData Poller::state() {
  MeterData copy;
  if (mutex_ != nullptr)
    xSemaphoreTake(mutex_, portMAX_DELAY);
  copy = state_;
  if (mutex_ != nullptr)
    xSemaphoreGive(mutex_);
  return copy;
}

uint32_t Poller::revision() {
  uint32_t r;
  if (mutex_ != nullptr)
    xSemaphoreTake(mutex_, portMAX_DELAY);
  r = revision_;
  if (mutex_ != nullptr)
    xSemaphoreGive(mutex_);
  return r;
}

int16_t Poller::loadSavedChannel(bool any_channel) {
  Preferences p;
  if (!p.begin("mirtek_ch", true))
    return -1;
  bool valid = p.getBool("valid", false);
  uint8_t saved = p.getUChar("ch", 0);
  p.end();
  if (!valid && saved == 0)
    return -1;
  if (any_channel)
    return (int16_t) saved;
  for (uint8_t i = 0; i < SCAN_CH_COUNT; i++) {
    if (SCAN_CH[i] == saved)
      return (int16_t) i;
  }
  return -1;
}

bool Poller::saveChannel(uint8_t ch) {
  Preferences p;
  if (!p.begin("mirtek_ch", false))
    return false;
  p.putUChar("ch", ch);
  p.putBool("valid", true);
  p.end();
  return true;
}

void Poller::publishState(const MeterData &data) {
  if (mutex_ != nullptr)
    xSemaphoreTake(mutex_, portMAX_DELAY);
  state_ = data;
  revision_++;
  if (mutex_ != nullptr)
    xSemaphoreGive(mutex_);
}

bool Poller::probeChannel(uint16_t addr, uint8_t ch) {
  uint8_t tx[96];
  uint8_t n = protocolBuild(addr, 0x01, nullptr, 0, tx);
  radio_.send(tx, n);
  RxPacket p;
  return protocolReceive(radio_, addr, 0x01, p, PROBE_TIMEOUT_MS) == RX_OK;
}

bool Poller::pollOnce(MeterData &result) {
  result = MeterData{};
  result.channel = scan_ch_;
  uint16_t addr = meter_addr_;
  uint8_t ok_count = 0;
  RxPacket p;
  RxResult last = RX_TIMEOUT;
  RxResult er = RX_TIMEOUT;

  protocolWake(radio_, addr);

  if (protocolAsk(radio_, addr, 0x1C, nullptr, 0, p, POLL_ATTEMPTS, RESPONSE_TIMEOUT_MS, POLL_GAP_MS, &er)) {
    parseDatetime(p, result);
    ok_count++;
  } else {
    last = er;
  }

  uint8_t sub = 0x00;
  if (protocolAsk(radio_, addr, 0x05, &sub, 1, p, POLL_ATTEMPTS, RESPONSE_TIMEOUT_MS, POLL_GAP_MS, &er)) {
    parseReadings(p, result);
    ok_count++;
  } else {
    last = er;
  }

  sub = 0x00;
  if (protocolAsk(radio_, addr, 0x2B, &sub, 1, p, POLL_ATTEMPTS, RESPONSE_TIMEOUT_MS, POLL_GAP_MS, &er)) {
    parseInstant(p, result);
    ok_count++;
  } else {
    last = er;
  }

  if (result.three_phase) {
    sub = 0x10;
    if (protocolAsk(radio_, addr, 0x2B, &sub, 1, p, POLL_ATTEMPTS, RESPONSE_TIMEOUT_MS, POLL_GAP_MS, &er)) {
      parsePhases(p, result);
      ok_count++;
    } else {
      last = er;
    }
  }

  if (protocolAsk(radio_, addr, 0x10, nullptr, 0, p, POLL_ATTEMPTS, RESPONSE_TIMEOUT_MS, POLL_GAP_MS, &er)) {
    parseConfig(p, result);
    ok_count++;
  } else {
    last = er;
  }

  if (protocolAsk(radio_, addr, 0x30, nullptr, 0, p, POLL_ATTEMPTS, RESPONSE_TIMEOUT_MS, POLL_GAP_MS, &er)) {
    parseGetInfo(p, result);
    ok_count++;
  } else {
    last = er;
  }

  result.online = ok_count > 0;
  result.error = result.online ? String("OK") : String(rxText(last));
  result.channel = scan_ch_;
  result.rssi = radio_.rssiDbm();
  result.lqi = radio_.lastLqi();
  result.duration_ms = 0;
  if (!result.online)
    logLine("опрос канал %u: ошибка (%s), ответов %u/6", scan_ch_, rxText(last), ok_count);
  return result.online;
}

void Poller::taskTrampoline(void *arg) {
  static_cast<Poller *>(arg)->taskLoop();
}

void Poller::handleProfileChange_() {
  MeterProfile pf;
  if (cfg_mutex_ != nullptr)
    xSemaphoreTake(cfg_mutex_, portMAX_DELAY);
  pf = pending_pf_;
  profile_changed_ = false;
  if (cfg_mutex_ != nullptr)
    xSemaphoreGive(cfg_mutex_);

  active_pf_ = pf;
  active_protocol_ = pf.protocol;
  delete nartis_;
  nartis_ = nullptr;
  want_poll_ = false;
  want_scan_ = false;
  rescan_requested_ = false;
  poll_count_ = 0;
  have_last_ = false;
  poll_interval_s_ = pf.poll_interval_s;

  if (active_protocol_ == METER_PROTO_MIRTEK) {
    radio_ok_ = radio_.begin();
    meter_addr_ = (uint16_t) pf.address.toInt();
    scan_all_ = pf.scan_all_channels;
    rescan_requested_ = true;
    if (radio_ok_) {
      int16_t idx = loadSavedChannel(scan_all_);
      if (idx >= 0) {
        scan_idx_ = (uint8_t) idx;
        scan_ch_ = channelAt(scan_idx_);
        scan_locked_ = true;
      } else {
        scan_locked_ = false;
        scan_idx_ = scan_all_ ? 0 : 3;
        scan_ch_ = channelAt(scan_idx_);
      }
      radio_.setChannel(scan_ch_);
    } else {
      scan_locked_ = false;
    }
    logLine("профиль «%s»: Миртек%s%s", pf.name.c_str(), radio_ok_ ? "" : ", CC1101 не найден",
            scan_locked_ ? "" : ", поиск канала");
  } else {
    radio_ok_ = false;
    nartis_ = new NartisRuntime(pf.protocol, pf.address, pf.freq_offset_hz);
    bool ok = nartis_->start();
    MeterData d;
    d.channel = nartis_->channel();
    d.online = false;
    d.scanning = false;
    d.error = ok ? String("ожидание опроса") : (nartis_->config_error.length() ? nartis_->config_error : String("ошибка инициализации"));
    d.rssi = 0;
    d.lqi = 0;
    publishState(d);
    logLine("профиль «%s»: %s%s%s", pf.name.c_str(), protocolName(active_protocol_),
            ok ? "" : ", ошибка: ", ok ? "" : d.error.c_str());
  }
}

void Poller::stepMirtek_() {
  if (want_scan_) {
    want_scan_ = false;
    rescan_requested_ = true;
  }
  if (want_poll_)
    want_poll_ = false;

  if (rescan_requested_) {
    rescan_requested_ = false;
    scan_locked_ = false;
    scan_idx_ = scan_all_ ? 0 : 3;
    scan_ch_ = channelAt(scan_idx_);
    logLine("поиск канала: %s, старт с %u", scan_all_ ? "все 0..255" : "сетка 45", scan_ch_);
  }

  uint16_t addr = meter_addr_;
  if (addr == 0) {
    MeterData d;
    d.channel = scan_ch_;
    d.online = false;
    d.scanning = false;
    d.error = "адрес счётчика не задан";
    if (!have_last_ || d.error != last_state_.error || d.channel != last_state_.channel)
      publishState(d);
    last_state_ = d;
    have_last_ = true;
    ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(200));
    return;
  }

  if (!radio_ok_) {
    radio_ok_ = radio_.begin();
    if (!radio_ok_) {
      MeterData d;
      d.channel = scan_ch_;
      d.online = false;
      d.scanning = false;
      d.error = "CC1101 не найден";
      publishState(d);
      ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(500));
      return;
    }
  }

  if (!scan_locked_) {
    radio_.setChannel(scan_ch_);
    MeterData prog;
    if (have_last_)
      prog = last_state_;
    prog.scanning = true;
    prog.channel = scan_ch_;
    prog.online = false;
    prog.error = "поиск канала";
    publishState(prog);
    last_state_ = prog;
    have_last_ = true;

    if (probeChannel(addr, scan_ch_)) {
      scan_locked_ = true;
      saveChannel(scan_ch_);
      logLine("скан %3u: ОТВЕТ, канал найден и сохранён", scan_ch_);
    } else {
      logLine("скан %3u: нет ответа", scan_ch_);
      uint16_t cnt = channelCount();
      if (cnt == 0)
        cnt = 1;
      scan_idx_ = (uint8_t) ((scan_idx_ + 1) % cnt);
      scan_ch_ = channelAt(scan_idx_);
      delay(5);
      return;
    }
  }

  if (scan_locked_) {
    radio_.setChannel(scan_ch_);
    uint32_t t0 = millis();
    MeterData result;
    bool ok = pollOnce(result);
    result.scanning = false;
    result.channel = scan_ch_;
    result.duration_ms = millis() - t0;
    result.last_poll_ms = millis();
    result.poll_count = ++poll_count_;
    if (ok) {
      logLine("опрос канал %u: OK, %lu мс, RSSI=%d", scan_ch_, (unsigned long) result.duration_ms,
              result.rssi);
    } else {
      scan_locked_ = false;
      logLine("опрос канал %u: нет связи — поиск заново", scan_ch_);
    }
    publishState(result);
    last_state_ = result;
    have_last_ = true;
  }

  if (scan_locked_) {
    uint32_t interval = poll_interval_s_;
    if (interval < 10)
      interval = 10;
    if (!want_poll_ && !want_scan_)
      ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(interval * 1000UL));
  } else {
    delay(5);
  }
}

void Poller::stepNartis_() {
  if (nartis_ == nullptr)
    return;

  if (want_scan_) {
    want_scan_ = false;
    if (active_protocol_ == METER_PROTO_NARTIS_RF433) {
      logLine("Нартис RF433: запрос повторного сопряжения");
      nartis_->requestRepair();
    } else {
      want_poll_ = true;
    }
  }

  nartis_->loop();

  if (!nartis_->cycle_active) {
    if (nartis_->isBusy()) {
      // Цикл запущен самим компонентом (например, после request_repair).
      nartis_->resetForCycle();
      nartis_->cycle_start_ms = millis();
      nartis_->cycle_active = true;
      logLine("%s: старт опроса", protocolName(active_protocol_));
    } else if (want_poll_ || (int32_t) (millis() - nartis_->next_poll_ms) >= 0) {
      want_poll_ = false;
      if (!nartis_->ready) {
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(200));
        return;
      }
      if (nartis_->startCycle()) {
        logLine("%s: старт опроса", protocolName(active_protocol_));
        // даём компоненту сразу шагнуть
        nartis_->loop();
      }
    } else {
      ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(10));
    }
  } else {
    if (!nartis_->isBusy()) {
      MeterData done = nartis_->finishCycle();
      done.last_poll_ms = millis();
      done.poll_count = ++poll_count_;
      publishState(done);
      last_state_ = done;
      have_last_ = true;
      uint32_t iv = poll_interval_s_;
      if (iv < 60)
        iv = 60;
      nartis_->next_poll_ms = millis() + iv * 1000UL;
    }
    ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(2));
  }
}

void Poller::taskLoop() {
  while (true) {
    if (profile_changed_) {
      handleProfileChange_();
      continue;
    }
    if (active_protocol_ == METER_PROTO_MIRTEK)
      stepMirtek_();
    else
      stepNartis_();
  }
}
