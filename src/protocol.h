#pragma once

#include <Arduino.h>
#include "cc1101.h"

enum RxResult : uint8_t {
  RX_OK = 0,
  RX_TIMEOUT,
  RX_INCOMPLETE,
  RX_BAD_CRC,
  RX_BAD_CMD,
  RX_FOREIGN,
};

struct RxPacket {
  uint8_t b[64];
  uint8_t len{0};
  bool crc_ok{false};
};

struct MeterData {
  bool online{false};
  bool scanning{false};
  uint8_t channel{20};
  String error{"нет данных"};
  uint32_t last_poll_ms{0};
  uint32_t duration_ms{0};
  uint32_t poll_count{0};

  uint8_t role{0};
  bool three_phase{true};
  bool have_time{false};
  uint8_t sec{0}, minute{0}, hour{0}, weekday{0}, day{0}, month{0}, year{0};
  String meter_time;

  bool have_energy{false};
  uint8_t dot{2};
  uint8_t tariff_count{1};
  double total_energy{0}, tariff1{0}, tariff2{0};

  bool have_instant{false};
  int32_t p_raw{0}, q_raw{0}, freq_raw{0}, cos_raw{0};
  int32_t v_raw[3]{0, 0, 0};
  int32_t i_raw[3]{0, 0, 0};
  double active_power{0}, reactive_power{0}, frequency{0}, cos_phi{0};
  double voltage[3]{0, 0, 0};
  double current[3]{0, 0, 0};

  bool have_phases{false};
  int32_t ph_cos[3]{0, 0, 0};
  int32_t ph_p[3]{0, 0, 0};
  int32_t ph_q[3]{0, 0, 0};
  int32_t ph_s[3]{0, 0, 0};
  int32_t temperature{0};

  bool have_config{false};
  uint8_t relay_present{0}, relay_type{0}, relay_status{0};
  uint8_t seal_present{0}, seal_status{0};
  uint8_t battery_full{0}, battery_left{0};
  String relay_text, seal_text;

  bool have_info{false};
  uint8_t board_id{0}, fw_major{0}, fw_minor{0};
  uint16_t fw_crc{0};
  uint32_t uptime{0}, sleep_time{0};
  uint8_t group{0}, flags{0}, uart[4]{0, 0, 0, 0};
  uint16_t battery_mv{0};
  bool have_battery{false};
  String firmware_version, firmware_crc, uart_modules;

  int rssi{0};
  uint8_t lqi{0};
};

uint8_t protocolCrc8(const uint8_t *data, size_t len);
uint8_t protocolBuild(uint16_t addr, uint8_t cmd, const uint8_t *data, uint8_t data_len, uint8_t *out);
RxResult protocolReceive(CC1101 &radio, uint16_t meter_addr, uint8_t expected_cmd,
                         RxPacket &out, uint32_t timeout_ms);

const char *rxText(RxResult r);
void protocolWake(CC1101 &radio, uint16_t meter_addr);
RxResult protocolQuery(CC1101 &radio, uint16_t meter_addr, uint8_t cmd,
                       const uint8_t *data, uint8_t data_len, RxPacket &out,
                       uint32_t timeout_ms);
bool protocolAsk(CC1101 &radio, uint16_t meter_addr, uint8_t cmd,
                 const uint8_t *data, uint8_t data_len, RxPacket &out,
                 uint8_t attempts, uint32_t timeout_ms, uint32_t gap_ms,
                 RxResult *last_result = nullptr);

void parseDatetime(const RxPacket &p, MeterData &r);
void parseReadings(const RxPacket &p, MeterData &r);
void parseInstant(const RxPacket &p, MeterData &r);
void parsePhases(const RxPacket &p, MeterData &r);
void parseConfig(const RxPacket &p, MeterData &r);
void parseGetInfo(const RxPacket &p, MeterData &r);
bool roleIsThreePhase(uint8_t role);
const char *roleName(uint8_t role);
const char *sealText(uint8_t status);
