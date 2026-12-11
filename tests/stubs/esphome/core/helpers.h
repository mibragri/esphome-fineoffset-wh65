// Host-test stand-in for the one helper the component uses (FNV-1, as in ESPHome).
#pragma once
#include <cstdint>
namespace esphome {
inline uint32_t fnv1_hash(const char *str) {
  uint32_t hash = 2166136261UL;
  for (; *str; ++str) {
    hash *= 16777619UL;
    hash ^= uint8_t(*str);
  }
  return hash;
}
}  // namespace esphome
