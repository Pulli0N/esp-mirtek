#pragma once

#include <Arduino.h>

void logInit();
void logLine(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
String logsJson(uint16_t max_lines = 150);
