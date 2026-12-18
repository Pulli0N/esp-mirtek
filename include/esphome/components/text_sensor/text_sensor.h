#pragma once

#include <functional>
#include <string>

namespace esphome {
namespace text_sensor {

class TextSensor {
 public:
  std::string name_;
  std::string state;
  std::function<void(const std::string &)> callback;

  void publish_state(const std::string &value) {
    state = value;
    if (callback)
      callback(value);
  }
  void publish_state(const char *value) { publish_state(std::string(value ? value : "")); }
  const std::string &get_name() const { return name_; }
  void set_name(const std::string &n) { name_ = n; }
};

}  // namespace text_sensor
}  // namespace esphome
