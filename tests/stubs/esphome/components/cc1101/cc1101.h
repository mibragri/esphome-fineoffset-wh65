// Host-test stand-in for the parts of ESPHome's cc1101 component the receiver uses.
#pragma once
#include <cstdint>
#include <vector>
#include "esphome/core/component.h"
namespace esphome::cc1101 {
class CC1101Listener {
 public:
  virtual void on_packet(const std::vector<uint8_t> &packet, float freq_offset, float rssi, uint8_t lqi) = 0;
};
class CC1101Component : public Component {};
}  // namespace esphome::cc1101
