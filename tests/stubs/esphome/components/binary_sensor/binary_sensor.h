// Host-test stand-in with ESPHome's has_state()/invalidate_state() semantics.
#pragma once
namespace esphome::binary_sensor {
class BinarySensor {
 public:
  bool has_state = false;
  bool state = false;
  void publish_state(bool v) {
    has_state = true;
    state = v;
  }
  void invalidate_state() { has_state = false; }
};
}  // namespace esphome::binary_sensor
