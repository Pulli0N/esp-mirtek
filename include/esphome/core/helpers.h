#pragma once

#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>

#define YESNO(b) ((b) ? "YES" : "NO")

namespace esphome {

inline uint32_t fnv1_hash(const char *s) {
  uint32_t h = 2166136261u;
  while (*s) {
    h ^= (uint8_t) *s++;
    h *= 16777619u;
  }
  return h;
}

inline uint32_t fnv1_hash(const std::string &s) { return fnv1_hash(s.c_str()); }

inline size_t format_hex_pretty_size(size_t len) {
  if (len == 0)
    return 1;
  size_t out = len * 3;  // xx + separator
  return out + 1;
}

inline char *format_hex_pretty_to(char *buf, const uint8_t *data, size_t len, char sep = '.') {
  char *p = buf;
  for (size_t i = 0; i < len; i++) {
    if (i > 0)
      *p++ = sep;
    static const char HEXDIG[] = "0123456789ABCDEF";
    *p++ = HEXDIG[data[i] >> 4];
    *p++ = HEXDIG[data[i] & 0x0F];
  }
  *p = '\0';
  return buf;
}

inline char *format_hex_pretty_to(char *buf, size_t buf_size, const uint8_t *data, size_t len, char sep = '.') {
  if (buf_size == 0)
    return buf;
  size_t pos = 0;
  for (size_t i = 0; i < len && pos + 3 < buf_size; i++) {
    if (i > 0)
      buf[pos++] = sep;
    static const char HEXDIG[] = "0123456789ABCDEF";
    buf[pos++] = HEXDIG[data[i] >> 4];
    buf[pos++] = HEXDIG[data[i] & 0x0F];
  }
  buf[pos] = '\0';
  return buf;
}

inline void buf_append_printf(char *buf, size_t buf_size, size_t pos, const char *fmt, ...) {
  if (buf_size == 0 || pos >= buf_size)
    return;
  va_list args;
  va_start(args, fmt);
  vsnprintf(buf + pos, buf_size - pos, fmt, args);
  va_end(args);
}

inline std::string format_hex_pretty(const uint8_t *data, size_t len, char sep = '.') {
  std::string out;
  out.reserve(format_hex_pretty_size(len));
  char buf[8];
  for (size_t i = 0; i < len; i++) {
    if (i > 0)
      out.push_back(sep);
    snprintf(buf, sizeof(buf), "%02X", data[i]);
    out += buf;
  }
  return out;
}

}  // namespace esphome
