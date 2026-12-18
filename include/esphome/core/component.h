#pragma once

#include <cstdint>
#include <functional>

namespace esphome {

namespace setup_priority {
static constexpr float DATA = 600.0f;
}

void compat_schedule_timeout(uint32_t ms, std::function<void()> cb);
void compat_process_timers();

class Component {
 public:
  virtual ~Component() = default;
  virtual void setup() {}
  virtual void loop() {}
  virtual void update() {}
  virtual void dump_config() {}
  virtual float get_setup_priority() const { return 0.0f; }

  void mark_failed() { failed_ = true; }
  bool is_failed() const { return failed_; }
  void set_timeout(uint32_t ms, std::function<void()> cb) { compat_schedule_timeout(ms, std::move(cb)); }

 protected:
  bool failed_{false};
};

class PollingComponent : public Component {};

}  // namespace esphome
