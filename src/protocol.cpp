#include "protocol.h"

static const uint8_t MASTER_LO = 0xFE;
static const uint8_t MASTER_HI = 0xFF;

uint8_t protocolCrc8(const uint8_t *data, size_t len) {
  uint8_t crc = 0;
  while (len--) {
    uint8_t b = *data++;
    for (uint8_t i = 0; i < 8; i++) {
      if ((crc ^ b) & 0x80)
        crc = (uint8_t) ((crc << 1) ^ 0xA9);
      else
        crc = (uint8_t) (crc << 1);
      b = (uint8_t) (b << 1);
    }
  }
  return crc;
}

uint8_t protocolBuild(uint16_t addr, uint8_t cmd, const uint8_t *data, uint8_t data_len, uint8_t *out) {
  uint8_t raw[48];
  uint8_t n = 0;

  raw[n++] = 0x73;
  raw[n++] = 0x55;
  raw[n++] = (uint8_t) (0x20 | (data_len & 0x1F));
  raw[n++] = 0x00;
  raw[n++] = (uint8_t) (addr & 0xFF);
  raw[n++] = (uint8_t) (addr >> 8);
  raw[n++] = MASTER_LO;
  raw[n++] = MASTER_HI;
  raw[n++] = cmd;
  raw[n++] = 0x00;
  raw[n++] = 0x00;
  raw[n++] = 0x00;
  raw[n++] = 0x00;

  for (uint8_t i = 0; i < data_len; i++)
    raw[n++] = data != nullptr ? data[i] : 0x00;

  raw[n] = protocolCrc8(raw + 2, (size_t) (n - 2));
  n++;
  raw[n++] = 0x55;

  uint8_t m = 0;
  out[m++] = raw[0];
  out[m++] = raw[1];
  for (uint8_t i = 2; i < n - 1; i++) {
    if (raw[i] == 0x55) {
      out[m++] = 0x73;
      out[m++] = 0x11;
    } else if (raw[i] == 0x73) {
      out[m++] = 0x73;
      out[m++] = 0x22;
    } else {
      out[m++] = raw[i];
    }
  }
  out[m++] = raw[n - 1];
  return m;
}

RxResult protocolReceive(CC1101 &radio, uint16_t meter_addr, uint8_t expected_cmd,
                         RxPacket &out, uint32_t timeout_ms) {
  out.len = 0;
  out.crc_ok = false;

  uint8_t raw[96];
  uint8_t raw_len = 0;
  uint8_t frag[96];

  uint32_t t0 = millis();
  bool saw_data = false;
  bool saw_crc_err = false;
  bool saw_cmd_err = false;
  bool saw_foreign = false;
  int8_t prefix = -1;

  while (millis() - t0 < timeout_ms) {
    if (!radio.checkReceive()) {
      delay(2);
      continue;
    }

    int n = radio.receive(frag);
    radio.restartRx();
    delay(2);

    if (n <= 0)
      continue;

    if (raw_len == 0) {
      if (n >= 2 && frag[0] == 0x73 && frag[1] == 0x55) {
        prefix = 0;
      } else if (n >= 3 && frag[1] == 0x73 && frag[2] == 0x55) {
        prefix = 1;
      } else {
        continue;
      }
      if (n <= prefix + 2)
        continue;
      if (frag[prefix + 2] & 0x20)
        continue;
    }

    int start = (prefix == 1) ? 1 : 0;
    if (n <= start)
      continue;

    if (raw_len + (n - start) > (int) sizeof(raw)) {
      raw_len = 0;
      prefix = -1;
      continue;
    }

    for (int i = start; i < n; i++)
      raw[raw_len++] = frag[i];
    saw_data = true;

    uint8_t d[96];
    uint8_t dn = 0;
    for (uint8_t i = 0; i < raw_len; i++) {
      if (raw[i] == 0x73 && (uint8_t) (i + 1) < raw_len) {
        if (raw[i + 1] == 0x11) {
          d[dn++] = 0x55;
          i++;
          continue;
        }
        if (raw[i + 1] == 0x22) {
          d[dn++] = 0x73;
          i++;
          continue;
        }
      }
      d[dn++] = raw[i];
    }

    if (dn < 3 || d[0] != 0x73 || d[1] != 0x55 || (d[2] & 0x20))
      continue;

    uint8_t total = (uint8_t) (15 + (d[2] & 0x1F));
    bool extra_byte = false;

    if (expected_cmd == 0x2B && dn >= total && d[total - 1] != 0x55 &&
        dn >= (uint8_t) (total + 1) && d[total] == 0x55) {
      total++;
      extra_byte = true;
    }

    if (dn < total || d[total - 1] != 0x55)
      continue;

    uint16_t src = (uint16_t) (d[6] | ((uint16_t) d[7] << 8));
    if (src != meter_addr) {
      saw_foreign = true;
      raw_len = 0;
      prefix = -1;
      continue;
    }

    memcpy(out.b, d, total);
    out.len = total;

    bool crc_checked = true;
    uint8_t calc = protocolCrc8(out.b + 2, (size_t) (total - 4));
    bool crc_ok = (calc == out.b[total - 2]);

    if (!crc_ok && expected_cmd == 0x2B && (extra_byte || total == 44)) {
      crc_checked = false;
      crc_ok = true;
    }

    if (!crc_ok) {
      saw_crc_err = true;
      raw_len = 0;
      prefix = -1;
      continue;
    }

    if (out.b[8] != expected_cmd) {
      saw_cmd_err = true;
      raw_len = 0;
      prefix = -1;
      continue;
    }

    out.crc_ok = crc_checked;
    return RX_OK;
  }

  if (saw_crc_err)
    return RX_BAD_CRC;
  if (saw_cmd_err)
    return RX_BAD_CMD;
  if (saw_foreign)
    return RX_FOREIGN;
  if (saw_data)
    return RX_INCOMPLETE;
  return RX_TIMEOUT;
}

const char *rxText(RxResult r) {
  switch (r) {
    case RX_OK:
      return "OK";
    case RX_TIMEOUT:
      return "нет ответа";
    case RX_INCOMPLETE:
      return "неполный ответ";
    case RX_BAD_CRC:
      return "ошибка CRC";
    case RX_BAD_CMD:
      return "ответ на другую команду";
    case RX_FOREIGN:
      return "ответ от другого устройства";
    default:
      return "?";
  }
}

void protocolWake(CC1101 &radio, uint16_t meter_addr) {
  for (uint8_t i = 0; i < 10; i++) {
    uint8_t tx[96];
    uint8_t n = protocolBuild(meter_addr, 0x01, nullptr, 0, tx);
    radio.send(tx, n);
    delay(200);
  }
}

RxResult protocolQuery(CC1101 &radio, uint16_t meter_addr, uint8_t cmd,
                       const uint8_t *data, uint8_t data_len, RxPacket &out,
                       uint32_t timeout_ms) {
  uint8_t tx[96];
  uint8_t n = protocolBuild(meter_addr, cmd, data, data_len, tx);
  radio.send(tx, n);
  return protocolReceive(radio, meter_addr, cmd, out, timeout_ms);
}

bool protocolAsk(CC1101 &radio, uint16_t meter_addr, uint8_t cmd,
                 const uint8_t *data, uint8_t data_len, RxPacket &out,
                 uint8_t attempts, uint32_t timeout_ms, uint32_t gap_ms,
                 RxResult *last_result) {
  for (uint8_t attempt = 0; attempt < attempts; attempt++) {
    RxResult result = protocolQuery(radio, meter_addr, cmd, data, data_len, out, timeout_ms);
    if (last_result != nullptr)
      *last_result = result;
    if (result == RX_OK) {
      if (gap_ms > 0)
        delay(gap_ms);
      return true;
    }
    if (attempt + 1 < attempts)
      delay(gap_ms > 0 ? gap_ms : 200);
  }
  if (gap_ms > 0)
    delay(gap_ms);
  return false;
}

static uint16_t rd_u16(const uint8_t *p) { return (uint16_t) (p[0] | ((uint16_t) p[1] << 8)); }
static uint32_t rd_u24(const uint8_t *p) {
  return (uint32_t) p[0] | ((uint32_t) p[1] << 8) | ((uint32_t) p[2] << 16);
}
static uint32_t rd_u32(const uint8_t *p) {
  return (uint32_t) p[0] | ((uint32_t) p[1] << 8) | ((uint32_t) p[2] << 16) | ((uint32_t) p[3] << 24);
}
static int32_t s16sm(const uint8_t *p) {
  uint16_t v = rd_u16(p);
  return (v & 0x8000) ? -(int32_t) (v & 0x7FFF) : (int32_t) v;
}
static int32_t s24sm(const uint8_t *p) {
  uint32_t v = rd_u24(p);
  return (v & 0x800000UL) ? -(int32_t) (v & 0x7FFFFFUL) : (int32_t) v;
}
static int32_t s8sm(uint8_t v) { return (v & 0x80) ? -(int32_t) (v & 0x7F) : (int32_t) v; }
static double scaleU32(uint32_t v, uint8_t dot) {
  static const double divs[] = {1.0, 10.0, 100.0, 1000.0};
  return (double) v / divs[dot & 3];
}

void parseDatetime(const RxPacket &packet, MeterData &r) {
  if (packet.len < 22)
    return;
  const uint8_t *d = packet.b + 13;
  r.role = packet.b[9];
  r.three_phase = roleIsThreePhase(r.role);
  r.sec = d[0];
  r.minute = d[1];
  r.hour = d[2];
  r.weekday = d[3];
  r.day = d[4];
  r.month = d[5];
  r.year = d[6];
  r.have_time = true;
  char buf[32];
  snprintf(buf, sizeof(buf), "%02u.%02u.%04u %02u:%02u:%02u", (unsigned) r.day, (unsigned) r.month,
           (unsigned) (2000 + r.year), (unsigned) r.hour, (unsigned) r.minute, (unsigned) r.sec);
  r.meter_time = buf;
}

void parseReadings(const RxPacket &packet, MeterData &r) {
  uint8_t dl = (packet.len >= 15) ? (uint8_t) (packet.b[2] & 0x1F) : 0;
  const uint8_t *d = packet.b + 13;
  if (dl == 30) {
    r.dot = (uint8_t) (d[1] & 0x03);
    r.tariff_count = (uint8_t) (((d[1] >> 6) & 0x03) + 1);
    r.total_energy = scaleU32(rd_u32(d + 6), r.dot);
    r.tariff1 = scaleU32(rd_u32(d + 14), r.dot);
    r.tariff2 = scaleU32(rd_u32(d + 18), r.dot);
    r.have_energy = true;
    return;
  }
  if (dl == 26) {
    r.dot = (uint8_t) (d[4] & 0x03);
    r.tariff_count = (uint8_t) (((d[4] >> 6) & 0x03) + 1);
    r.total_energy = scaleU32(rd_u32(d + 0), r.dot);
    r.tariff1 = scaleU32(rd_u32(d + 10), r.dot);
    r.tariff2 = scaleU32(rd_u32(d + 14), r.dot);
    r.have_energy = true;
  }
}

void parseInstant(const RxPacket &packet, MeterData &r) {
  uint8_t dl = (packet.len >= 15) ? (uint8_t) (packet.b[2] & 0x1F) : 0;
  const uint8_t *d = packet.b + 13;
  if (dl == 30) {
    r.p_raw = (int32_t) rd_u24(d + 5);
    r.q_raw = s24sm(d + 8);
    r.freq_raw = (int32_t) rd_u16(d + 11);
    r.cos_raw = s16sm(d + 13);
    r.v_raw[0] = (int32_t) rd_u16(d + 15);
    r.v_raw[1] = (int32_t) rd_u16(d + 17);
    r.v_raw[2] = (int32_t) rd_u16(d + 19);
    r.i_raw[0] = (int32_t) rd_u24(d + 21);
    r.i_raw[1] = (int32_t) rd_u24(d + 24);
    r.i_raw[2] = (int32_t) rd_u24(d + 27);
  } else if (dl == 29 || dl == 28 || dl == 25) {
    r.p_raw = (int32_t) rd_u16(d + 5);
    r.q_raw = s16sm(d + 7);
    r.freq_raw = (int32_t) rd_u16(d + 9);
    r.cos_raw = s16sm(d + 11);
    r.v_raw[0] = (int32_t) rd_u16(d + 13);
    r.v_raw[1] = (int32_t) rd_u16(d + 15);
    r.v_raw[2] = (int32_t) rd_u16(d + 17);
    if (dl == 25) {
      r.i_raw[0] = (int32_t) rd_u16(d + 19);
      r.i_raw[1] = (int32_t) rd_u16(d + 21);
      r.i_raw[2] = (int32_t) rd_u16(d + 23);
    } else {
      r.i_raw[0] = (int32_t) rd_u24(d + 19);
      r.i_raw[1] = (int32_t) rd_u24(d + 22);
      r.i_raw[2] = (int32_t) rd_u24(d + 25);
    }
  } else {
    return;
  }

  r.active_power = (double) r.p_raw;
  r.reactive_power = (double) r.q_raw;
  r.frequency = (double) r.freq_raw / 100.0;
  r.cos_phi = (double) r.cos_raw / 1000.0;
  for (uint8_t i = 0; i < 3; i++) {
    r.voltage[i] = (double) r.v_raw[i] / 100.0;
    r.current[i] = (double) r.i_raw[i] / 1000.0;
  }
  r.have_instant = true;
}

void parsePhases(const RxPacket &packet, MeterData &r) {
  uint8_t dl = (packet.len >= 15) ? (uint8_t) (packet.b[2] & 0x1F) : 0;
  if (dl < 30)
    return;
  const uint8_t *d = packet.b + 13;
  for (uint8_t i = 0; i < 3; i++) {
    r.ph_cos[i] = s16sm(d + 5 + i * 2);
    r.ph_p[i] = (int32_t) rd_u16(d + 11 + i * 2);
    r.ph_q[i] = s16sm(d + 17 + i * 2);
    r.ph_s[i] = (int32_t) rd_u16(d + 23 + i * 2);
  }
  r.temperature = s8sm(d[29]);
  r.have_phases = true;
}

void parseConfig(const RxPacket &packet, MeterData &r) {
  uint8_t dl = (packet.len >= 15) ? (uint8_t) (packet.b[2] & 0x1F) : 0;
  if (dl < 7)
    return;
  const uint8_t *d = packet.b + 13;
  if (dl < 19) {
    r.battery_full = d[4];
    r.battery_left = d[5];
    uint8_t role = (dl >= 8) ? d[7] : d[6];
    if (r.role == 0) {
      r.role = role;
      r.three_phase = roleIsThreePhase(r.role);
    }
    r.have_config = true;
    return;
  }
  r.battery_full = d[4];
  r.battery_left = d[5];
  r.relay_present = d[11];
  r.relay_type = d[12];
  r.relay_status = d[13];
  r.seal_present = d[14];
  r.seal_status = d[15];
  if (r.role == 0) {
    r.role = d[10];
    r.three_phase = roleIsThreePhase(r.role);
  }
  r.relay_text = (r.relay_present & 0x01) ? ((r.relay_status & 0x01) ? "разомкнуто" : "замкнуто")
                                          : "нет реле";
  r.seal_text = sealText(r.seal_status);
  r.have_config = true;
}

void parseGetInfo(const RxPacket &packet, MeterData &r) {
  uint8_t dl = (packet.len >= 15) ? (uint8_t) (packet.b[2] & 0x1F) : 0;
  if (dl < 27)
    return;
  const uint8_t *d = packet.b + 13;
  r.board_id = d[0];
  r.fw_major = d[1];
  r.fw_minor = d[2];
  r.fw_crc = rd_u16(d + 3);
  r.uptime = rd_u32(d + 5);
  r.sleep_time = rd_u32(d + 9);
  r.group = d[13];
  r.flags = d[14];
  r.uart[0] = d[25];
  r.uart[1] = d[26];
  if (dl >= 28)
    r.uart[2] = d[27];
  if (dl >= 29)
    r.uart[3] = d[28];
  if (dl >= 31) {
    r.battery_mv = rd_u16(d + 29);
    r.have_battery = true;
  }
  char buf[24];
  snprintf(buf, sizeof(buf), "%u.%u", r.fw_major, r.fw_minor);
  r.firmware_version = buf;
  snprintf(buf, sizeof(buf), "0x%04X", r.fw_crc);
  r.firmware_crc = buf;
  snprintf(buf, sizeof(buf), "%u/%u/%u/%u", r.uart[0], r.uart[1], r.uart[2], r.uart[3]);
  r.uart_modules = buf;
  r.have_info = true;
}

bool roleIsThreePhase(uint8_t role) {
  switch (role) {
    case 0x10: case 0x11: case 0x30: case 0x31: case 0x38: case 0x39:
    case 0x50: case 0x51: case 0x58: case 0x59: case 0x70: case 0x71:
    case 0x78: case 0x79: case 0x90: case 0x91: case 0x98: case 0x99:
    case 0xB0: case 0xB1:
      return false;
    default:
      return true;
  }
}

const char *roleName(uint8_t role) {
  switch (role) {
    case 0x00: return "внешний модуль активной энергии";
    case 0x01: return "внешний модуль реактивной энергии";
    case 0x02: return "внешний модуль импульсов";
    case 0x10: return "1ф 2-элементный активный однонаправленный";
    case 0x20: return "3ф активный однонаправленный";
    case 0x28: return "3ф трансформаторный активный однонаправленный";
    case 0x30: return "1ф 1-элементный активный однонаправленный";
    case 0x38: return "1ф 2-элементный активный двунаправленный";
    case 0x40: return "3ф активный двунаправленный";
    case 0x48: return "3ф трансформаторный активный двунаправленный";
    case 0x50: return "1ф 1-элементный активный двунаправленный";
    case 0x58: return "1ф 2-элементный активный однонаправленный с параметрами сети";
    case 0x60: return "3ф активный однонаправленный с параметрами сети";
    case 0x68: return "3ф трансформаторный активный однонаправленный с параметрами сети";
    case 0x70: return "1ф 1-элементный активный однонаправленный с параметрами сети";
    case 0x78: return "1ф 2-элементный активный двунаправленный с параметрами сети";
    case 0x80: return "3ф активный двунаправленный с параметрами сети";
    case 0x88: return "3ф трансформаторный активный двунаправленный с параметрами сети";
    case 0x90: return "1ф 1-элементный активно-реактивный";
    case 0x98: return "1ф 2-элементный активно-реактивный";
    case 0xA0: return "3ф активно-реактивный";
    case 0xA8: return "3ф трансформаторный активно-реактивный";
    case 0xB0: return "1ф 1-элементный активный двунаправленный с параметрами сети";
    default: return "неизвестная роль";
  }
}

const char *sealText(uint8_t status) {
  switch (status) {
    case 0: return "OK";
    case 1: return "вскрыта пломба клеммника";
    case 2: return "вскрыта пломба корпуса";
    case 3: return "вскрыты пломбы клеммника и корпуса";
    default: return "нестандартный код";
  }
}
