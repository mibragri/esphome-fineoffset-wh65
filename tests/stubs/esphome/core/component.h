// Host-test stand-in for esphome/core/component.h: only what the component uses.
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>
namespace esphome {
namespace setup_priority {
constexpr float DATA = 600.0f;
}
class Component {
 public:
  virtual ~Component() = default;
  virtual void setup() {}
  virtual void loop() {}
  virtual void dump_config() {}
  virtual float get_setup_priority() const { return 0; }
  bool is_failed() const { return this->failed_; }
  void mark_failed() { this->failed_ = true; }
  // Recorded, run by the test on demand.
  void set_interval(const char *name, uint32_t interval, std::function<void()> &&f) {
    this->intervals.push_back({name, interval, std::move(f)});
  }
  struct Interval {
    std::string name;
    uint32_t ms;
    std::function<void()> fn;
  };
  std::vector<Interval> intervals;

 protected:
  bool failed_{false};
};
}  // namespace esphome
