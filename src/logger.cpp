#include "logger.h"

#include <ArduinoJson.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <stdarg.h>

static const uint16_t LOG_LINES = 300;
static const uint8_t LOG_LEN = 160;

static char log_buf[LOG_LINES][LOG_LEN];
static uint16_t log_head = 0;
static uint16_t log_count = 0;
static SemaphoreHandle_t log_mutex = nullptr;

void logInit() {
  if (log_mutex == nullptr)
    log_mutex = xSemaphoreCreateMutex();
  log_count = 0;
  log_head = 0;
}

void logLine(const char *fmt, ...) {
  char msg[128];
  va_list args;
  va_start(args, fmt);
  vsnprintf(msg, sizeof(msg), fmt, args);
  va_end(args);

  uint32_t ms = millis();
  char line[LOG_LEN];
  snprintf(line, sizeof(line), "%lu.%03lu %s", (unsigned long) (ms / 1000), (unsigned long) (ms % 1000), msg);

  if (log_mutex != nullptr)
    xSemaphoreTake(log_mutex, portMAX_DELAY);
  strncpy(log_buf[log_head], line, LOG_LEN - 1);
  log_buf[log_head][LOG_LEN - 1] = '\0';
  log_head = (uint16_t) ((log_head + 1) % LOG_LINES);
  if (log_count < LOG_LINES)
    log_count++;
  if (log_mutex != nullptr)
    xSemaphoreGive(log_mutex);

  Serial.println(line);
}

String logsJson(uint16_t max_lines) {
  JsonDocument doc;
  JsonArray arr = doc["lines"].to<JsonArray>();

  if (log_mutex != nullptr)
    xSemaphoreTake(log_mutex, portMAX_DELAY);
  uint16_t n = log_count;
  if (max_lines > 0 && n > max_lines)
    n = max_lines;
  uint16_t start = (uint16_t) ((log_head + LOG_LINES - n) % LOG_LINES);
  for (uint16_t i = 0; i < n; i++) {
    const char *s = log_buf[(start + i) % LOG_LINES];
    arr.add(s);
  }
  if (log_mutex != nullptr)
    xSemaphoreGive(log_mutex);

  String out;
  serializeJson(doc, out);
  return out;
}
