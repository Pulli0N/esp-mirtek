#include "poller.h"
#include "logger.h"

#include <Preferences.h>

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

Poller::Poller(CC1101 &radio) : radio_(radio) {}

uint8_t Poller::channelAt(uint8_t idx) const {
  return scan_all_ ? idx : SCAN_CH[idx % SCAN_CH_COUNT];
}

uint8_t Poller::channelCount() const {
  return scan_all_ ? 255 : SCAN_CH_COUNT;  // 255 => 256 значений (0..255)
}

bool Poller::begin(bool scan_all) {
  scan_all_ = scan_all;
  radio_ok_ = radio_.begin();
  mutex_ = xSemaphoreCreateMutex();
  if (mutex_ == nullptr)
    return false;

  int16_t idx = loadSavedChannel(scan_all_);
  if (idx >= 0) {
    scan_idx_ = (uint8_t) idx;
    scan_ch_ = channelAt(scan_idx_);
    scan_locked_ = true;
  } else {
    if (scan_all_) {
      scan_idx_ = 0;
      scan_ch_ = 0;
    } else {
      scan_idx_ = 3;  // штатный канал 20
      scan_ch_ = SCAN_CH[scan_idx_];
    }
    scan_locked_ = false;
  }

  if (radio_ok_) {
    radio_.setChannel(scan_ch_);
    BaseType_t ok = xTaskCreatePinnedToCore(taskTrampoline, "mirtek_poll", 8192, this, 1, &task_, 1);
    if (ok != pdPASS)
      return false;
  }
  return radio_ok_;
}

void Poller::setScanAll(bool all) {
  if (scan_all_ != all) {
    scan_all_ = all;
    rescan_requested_ = true;
    if (task_ != nullptr)
      xTaskNotifyGive(task_);
  }
}

void Poller::requestPoll() {
  if (task_ != nullptr)
    xTaskNotifyGive(task_);
}

void Poller::requestScan() {
  rescan_requested_ = true;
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

void Poller::taskLoop() {
  MeterData last;
  bool have_last = false;

  while (true) {
    uint16_t addr = meter_addr_;
    if (addr == 0) {
      MeterData d;
      d.channel = scan_ch_;
      d.online = false;
      d.scanning = false;
      d.error = "адрес счётчика не задан";
      if (!have_last || d.error != last.error || d.channel != last.channel)
        publishState(d);
      last = d;
      have_last = true;
      ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(500));
      continue;
    }

    if (rescan_requested_) {
      rescan_requested_ = false;
      scan_locked_ = false;
      if (scan_all_) {
        scan_idx_ = 0;
        scan_ch_ = 0;
      } else {
        scan_idx_ = 3;
        scan_ch_ = SCAN_CH[scan_idx_];
      }
      logLine("поиск канала: %s, старт с %u", scan_all_ ? "все 0..255" : "сетка 45", scan_ch_);
    }

    if (!scan_locked_) {
      radio_.setChannel(scan_ch_);
      MeterData prog;
      if (have_last)
        prog = last;
      prog.scanning = true;
      prog.channel = scan_ch_;
      prog.online = false;
      prog.error = "поиск канала";
      publishState(prog);
      last = prog;
      have_last = true;

      if (probeChannel(addr, scan_ch_)) {
        scan_locked_ = true;
        saveChannel(scan_ch_);
        logLine("скан %3u: ОТВЕТ, канал найден и сохранён", scan_ch_);
      } else {
        logLine("скан %3u: нет ответа", scan_ch_);
        uint8_t cnt = channelCount();
        if (cnt == 0)
          cnt = 1;
        if (scan_all_)
          scan_idx_ = (uint8_t) ((scan_idx_ + 1) & 0xFF);
        else
          scan_idx_ = (uint8_t) ((scan_idx_ + 1) % cnt);
        scan_ch_ = channelAt(scan_idx_);
        delay(10);
        continue;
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
      last = result;
      have_last = true;
    }

    if (scan_locked_) {
      uint32_t interval = poll_interval_s_;
      if (interval < 10)
        interval = 10;
      ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(interval * 1000UL));
    } else {
      delay(10);
    }
  }
}
