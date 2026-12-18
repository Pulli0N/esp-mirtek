#pragma once

#include <functional>
#include <string>

namespace esphome {
namespace binary_sensor {

class BinarySensor {
 public:
  std::string name_;
  bool state{false};
  std::function<void(bool)> callback;

  void publish_state(bool value) {
    state = value;
    if (callback)
      callback(value);
  }
  const std::string &get_name() const { return name_; }
  void set_name(const std::string &n) { name_ = n; }
};

}  // namespace binary_sensor
}  // namespace esphome
