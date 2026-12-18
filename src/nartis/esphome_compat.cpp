#include "esphome/core/log.h"
#include "esphome/core/preferences.h"
#include "esphome/core/component.h"
#include "esphome/core/application.h"
#include "logger.h"

#include <cstdarg>
#include <cstdio>
#include <vector>

namespace esphome {

struct CompatTimer {
  uint32_t due;
  std::function<void()> cb;
};

static std::vector<CompatTimer> timers;

void compat_schedule_timeout(uint32_t ms, std::function<void()> cb) {
  timers.push_back({::millis() + ms, std::move(cb)});
}

void compat_process_timers() {
  uint32_t now = ::millis();
  for (size_t i = 0; i < timers.size();) {
    if ((int32_t) (now - timers[i].due) >= 0) {
      auto cb = std::move(timers[i].cb);
      timers.erase(timers.begin() + i);
      if (cb)
        cb();
    } else {
      i++;
    }
  }
}

void compat_log(char level, const char *tag, const char *fmt, ...) {
  if (level == 'V' || level == 'v')
    return;
  char msg[256];
  va_list args;
  va_start(args, fmt);
  vsnprintf(msg, sizeof(msg), fmt, args);
  va_end(args);
  logLine("[%s] %s", tag ? tag : "nartis", msg);
}

ESPPreferences compat_prefs;
ESPPreferences *global_preferences = &compat_prefs;
Application App;

}  // namespace esphome
