#pragma once

#include <Arduino.h>
#include <SPI.h>

// Подключение CC1101 (как у проверенного шлюза).
static const uint8_t PIN_CC_SCK = 18;
static const uint8_t PIN_CC_MISO = 19;
static const uint8_t PIN_CC_MOSI = 23;
static const uint8_t PIN_CC_CS = 5;
static const uint8_t PIN_CC_GDO0 = 22;

class CC1101 {
 public:
  bool begin();
  uint8_t version() const { return version_; }
  void setChannel(uint8_t ch);
  void send(const uint8_t *packet, uint8_t len);
  bool checkReceive();
  uint8_t receive(uint8_t *buf);
  void restartRx();

  uint8_t lastRssiRaw() const { return last_rssi_raw_; }
  uint8_t lastLqi() const { return last_lqi_; }
  int rssiDbm() const {
    int raw = last_rssi_raw_;
    return (raw >= 128) ? (raw - 256) / 2 - 74 : raw / 2 - 74;
  }

 private:
  void writeReg(uint8_t addr, uint8_t value);
  uint8_t readReg(uint8_t addr);
  uint8_t readStatus(uint8_t addr);
  void strobe(uint8_t cmd);
  void writeBurst(uint8_t addr, const uint8_t *buf, uint8_t len);
  void readBurst(uint8_t addr, uint8_t *buf, uint8_t len);

  uint8_t version_{0};
  uint8_t last_rssi_raw_{0};
  uint8_t last_lqi_{0};
};
