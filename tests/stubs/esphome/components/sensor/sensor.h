// Host-test stand-in: records every published state.
#pragma once
#include <cmath>
#include <vector>
namespace esphome::sensor {
class Sensor {
 public:
  std::vector<float> hist;
  float state = NAN;
  void publish_state(float v) {
    state = v;
    hist.push_back(v);
  }
};
}  // namespace esphome::sensor
