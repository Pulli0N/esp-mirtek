#pragma once

#include <cstdint>
#include "esphome/core/defines.h"

namespace esphome {

struct LogString {
  const char *s;
};

void compat_log(char level, const char *tag, const char *fmt, ...) __attribute__((format(printf, 3, 4)));

}  // namespace esphome

#define LOG_STR(x) ([]() -> const ::esphome::LogString * { static const ::esphome::LogString v{x}; return &v; }())
#define LOG_STR_ARG(p) ((p) != nullptr ? (p)->s : "")
#define LOG_STR_LITERAL(x) (x)

#define ESP_LOGE(tag, ...) ::esphome::compat_log('E', (tag), __VA_ARGS__)
#define ESP_LOGW(tag, ...) ::esphome::compat_log('W', (tag), __VA_ARGS__)
#define ESP_LOGI(tag, ...) ::esphome::compat_log('I', (tag), __VA_ARGS__)
#define ESP_LOGCONFIG(tag, ...) ::esphome::compat_log('C', (tag), __VA_ARGS__)
#define ESP_LOGD(tag, ...) ::esphome::compat_log('D', (tag), __VA_ARGS__)
#define ESP_LOGV(tag, ...) ::esphome::compat_log('V', (tag), __VA_ARGS__)
#define ESP_LOGVV(tag, ...) ::esphome::compat_log('v', (tag), __VA_ARGS__)

#define LOG_PIN(...) do { } while (0)
#define LOG_SENSOR(...) do { } while (0)
#define LOG_TEXT_SENSOR(...) do { } while (0)
#define LOG_BINARY_SENSOR(...) do { } while (0)
#define LOG_UPDATE_INTERVAL(...) do { } while (0)
