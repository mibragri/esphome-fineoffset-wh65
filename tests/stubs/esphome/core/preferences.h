// Host-test stand-in: one in-memory store that outlives component instances,
// so a test can "reboot" by building a new component.
#pragma once
#include <cstdint>
#include <cstring>
#include <map>
#include <vector>
namespace esphome {
struct PrefStore {
  std::map<uint32_t, std::vector<uint8_t>> data;
  int syncs = 0;
};
extern PrefStore g_prefs;
class ESPPreferenceObject {
 public:
  ESPPreferenceObject() = default;
  explicit ESPPreferenceObject(uint32_t key) : key_(key), valid_(true) {}
  template<typename T> bool save(const T *src) {
    if (!valid_)
      return false;
    auto &v = g_prefs.data[key_];
    v.assign(reinterpret_cast<const uint8_t *>(src), reinterpret_cast<const uint8_t *>(src) + sizeof(T));
    return true;
  }
  template<typename T> bool load(T *dest) {
    auto it = g_prefs.data.find(key_);
    if (!valid_ || it == g_prefs.data.end() || it->second.size() != sizeof(T))
      return false;
    std::memcpy(dest, it->second.data(), sizeof(T));
    return true;
  }

 private:
  uint32_t key_{0};
  bool valid_{false};
};
struct Preferences {
  template<typename T> ESPPreferenceObject make_preference(uint32_t key, bool) { return ESPPreferenceObject(key); }
  bool sync() {
    g_prefs.syncs++;
    return true;
  }
};
extern Preferences *global_preferences;
}  // namespace esphome
