#include "cc1101.h"

static const uint8_t RF_SETTINGS[] = {
    0x0D, 0x2E, 0x06, 0x4F, 0xD3, 0x91, 0x3C, 0x00, 0x41, 0x00, 0x14, 0x0F,
    0x00, 0x10, 0x8B, 0x54, 0xD9, 0x83, 0x13, 0xD2, 0xAA, 0x31, 0x07, 0x0C,
    0x08, 0x16, 0x6C, 0x03, 0x40, 0x91, 0x87, 0x6B, 0xF8, 0x56, 0x10, 0xE9,
    0x2A, 0x00, 0x1F, 0x41, 0x00, 0x59, 0x59, 0x3F, 0x81, 0x35, 0x09,
};

void CC1101::writeReg(uint8_t addr, uint8_t value) {
  SPI.beginTransaction(SPISettings(4000000, MSBFIRST, SPI_MODE0));
  digitalWrite(PIN_CC_CS, LOW);
  SPI.transfer(addr);
  SPI.transfer(value);
  digitalWrite(PIN_CC_CS, HIGH);
  SPI.endTransaction();
}

uint8_t CC1101::readReg(uint8_t addr) {
  SPI.beginTransaction(SPISettings(4000000, MSBFIRST, SPI_MODE0));
  digitalWrite(PIN_CC_CS, LOW);
  SPI.transfer(addr | 0x80);
  uint8_t v = SPI.transfer(0);
  digitalWrite(PIN_CC_CS, HIGH);
  SPI.endTransaction();
  return v;
}

uint8_t CC1101::readStatus(uint8_t addr) {
  SPI.beginTransaction(SPISettings(4000000, MSBFIRST, SPI_MODE0));
  digitalWrite(PIN_CC_CS, LOW);
  SPI.transfer(addr | 0xC0);
  uint8_t v = SPI.transfer(0);
  digitalWrite(PIN_CC_CS, HIGH);
  SPI.endTransaction();
  return v;
}

void CC1101::strobe(uint8_t cmd) {
  SPI.beginTransaction(SPISettings(4000000, MSBFIRST, SPI_MODE0));
  digitalWrite(PIN_CC_CS, LOW);
  SPI.transfer(cmd);
  digitalWrite(PIN_CC_CS, HIGH);
  SPI.endTransaction();
}

void CC1101::writeBurst(uint8_t addr, const uint8_t *buf, uint8_t len) {
  SPI.beginTransaction(SPISettings(4000000, MSBFIRST, SPI_MODE0));
  digitalWrite(PIN_CC_CS, LOW);
  SPI.transfer(addr | 0x40);
  for (uint8_t i = 0; i < len; i++)
    SPI.transfer(buf[i]);
  digitalWrite(PIN_CC_CS, HIGH);
  SPI.endTransaction();
}

void CC1101::readBurst(uint8_t addr, uint8_t *buf, uint8_t len) {
  SPI.beginTransaction(SPISettings(4000000, MSBFIRST, SPI_MODE0));
  digitalWrite(PIN_CC_CS, LOW);
  SPI.transfer(addr | 0xC0);
  for (uint8_t i = 0; i < len; i++)
    buf[i] = SPI.transfer(0);
  digitalWrite(PIN_CC_CS, HIGH);
  SPI.endTransaction();
}

bool CC1101::begin() {
  pinMode(PIN_CC_CS, OUTPUT);
  digitalWrite(PIN_CC_CS, HIGH);
  pinMode(PIN_CC_GDO0, INPUT);
  SPI.begin(PIN_CC_SCK, PIN_CC_MISO, PIN_CC_MOSI, PIN_CC_CS);
  delay(10);

  version_ = readStatus(0x31);
  if (version_ == 0x00 || version_ == 0xFF)
    return false;

  strobe(0x30);  // SRES
  delay(5);
  writeBurst(0x00, RF_SETTINGS, (uint8_t) sizeof(RF_SETTINGS));
  writeReg(0x3E, 0xC4);  // PATABLE
  strobe(0x33);  // SCAL
  delay(1);
  strobe(0x3A);  // SFRX
  strobe(0x3B);  // SFTX
  strobe(0x34);  // SRX
  return true;
}

void CC1101::setChannel(uint8_t ch) {
  strobe(0x36);  // SIDLE
  writeReg(0x0A, ch);
  strobe(0x33);  // SCAL
  delay(1);
  strobe(0x3A);  // SFRX
  strobe(0x3B);  // SFTX
  strobe(0x34);  // SRX
}

void CC1101::send(const uint8_t *packet, uint8_t len) {
  strobe(0x36);  // SIDLE
  strobe(0x33);  // SCAL
  delay(1);
  strobe(0x3B);  // SFTX
  strobe(0x36);  // SIDLE
  writeReg(0x3E, 0xC4);

  uint8_t legacy[96];
  legacy[0] = len;
  memcpy(legacy + 1, packet, len);
  uint8_t size = len + 1;

  writeReg(0x3F, size);
  writeBurst(0x3F, legacy, size);

  strobe(0x36);  // SIDLE
  strobe(0x35);  // STX

  // Ждём завершения передачи по MARCSTATE (не требуем GDO0).
  uint32_t start = millis();
  bool saw_tx = false;
  while (millis() - start < 30) {
    uint8_t ms = readStatus(0x35) & 0x1F;
    if (ms == 0x13 || ms == 0x14) {  // TX / TX_END
      saw_tx = true;
      break;
    }
    delay(1);
  }
  start = millis();
  if (saw_tx) {
    while (millis() - start < 150) {
      uint8_t ms = readStatus(0x35) & 0x1F;
      if (ms != 0x13 && ms != 0x14 && ms != 0x15 && ms != 0x10)
        break;
      delay(1);
    }
  } else {
    delay(12);
  }

  strobe(0x3B);  // SFTX
  strobe(0x3A);  // SFRX
  strobe(0x34);  // SRX
}

bool CC1101::checkReceive() {
  uint8_t rxbytes = readStatus(0x3B) & 0x7F;
  if (rxbytes == 0)
    return false;
  // PKTSTATUS.SFD = 1 — приём пакета ещё идёт; ждём конца.
  if (readStatus(0x38) & 0x08)
    return false;
  return true;
}

uint8_t CC1101::receive(uint8_t *buf) {
  uint8_t rxbytes = readStatus(0x3B);
  if ((rxbytes & 0x7F) == 0)
    return 0;

  uint8_t size = readReg(0x3F);
  if (size == 0 || size > 64) {
    strobe(0x3A);
    strobe(0x34);
    return 0;
  }

  readBurst(0x3F, buf, size);
  uint8_t status[2];
  readBurst(0x3F, status, 2);
  last_rssi_raw_ = status[0];
  last_lqi_ = status[1];

  strobe(0x3A);
  strobe(0x34);
  return size;
}

void CC1101::restartRx() {
  strobe(0x36);  // SIDLE
  strobe(0x3A);  // SFRX
  strobe(0x3B);  // SFTX
  strobe(0x34);  // SRX
}
