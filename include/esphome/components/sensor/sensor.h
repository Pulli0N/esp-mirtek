#pragma once

#include <cmath>
#include <cstdint>
#include <functional>
#include <string>

namespace esphome {
namespace sensor {

class Sensor {
 public:
  std::string name_;
  float state{NAN};
  bool has_state{false};
  std::function<void(float)> callback;

  void publish_state(float value) {
    state = value;
    has_state = true;
    if (callback)
      callback(value);
  }
  const std::string &get_name() const { return name_; }
  void set_name(const std::string &n) { name_ = n; }
};

}  // namespace sensor
}  // namespace esphome
