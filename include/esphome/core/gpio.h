#pragma once

#include <Arduino.h>

namespace esphome {
namespace gpio {
enum Flags : uint8_t {
  FLAG_NONE = 0,
  FLAG_INPUT = 0x01,
  FLAG_OUTPUT = 0x02,
  FLAG_OPEN_DRAIN = 0x04,
  FLAG_PULLUP = 0x08,
  FLAG_PULLDOWN = 0x10,
};
}  // namespace gpio

class ISRInternalGPIOPin {
 public:
  ISRInternalGPIOPin() = default;
  explicit ISRInternalGPIOPin(int pin) : pin_(pin) {}
  void digital_write(bool value) const { digitalWrite(pin_, value ? HIGH : LOW); }
  bool digital_read() const { return digitalRead(pin_) == HIGH; }
  void pin_mode(gpio::Flags flags) const {
    if (flags & gpio::FLAG_OUTPUT)
      pinMode(pin_, OUTPUT);
    else
      pinMode(pin_, INPUT);
  }

 private:
  int pin_{-1};
};

class InternalGPIOPin {
 public:
  InternalGPIOPin() = default;
  explicit InternalGPIOPin(int pin) : pin_(pin) {}
  void setup() {}
  int get_pin() const { return pin_; }
  ISRInternalGPIOPin to_isr() const { return ISRInternalGPIOPin(pin_); }

 private:
  int pin_{-1};
};

}  // namespace esphome
