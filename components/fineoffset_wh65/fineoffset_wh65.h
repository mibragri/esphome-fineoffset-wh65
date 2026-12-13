// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <vector>

#include "esphome/components/binary_sensor/binary_sensor.h"
#include "esphome/components/cc1101/cc1101.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/core/component.h"
#include "esphome/core/preferences.h"
#include "wh65_decode.h"

namespace esphome::fineoffset_wh65 {

// Learning: an ID is learned once it was heard at least LEARN_PACKETS times,
// learning has run for at least LEARN_MIN_MS, and no other ID was heard in the
// last LEARN_QUIET_MS. One array in range: learned after three minutes. While
// another ID is heard at least every 30 minutes, nothing is learned.
static constexpr uint8_t LEARN_PACKETS = 3;
static constexpr uint32_t LEARN_MIN_MS = 180000;
static constexpr uint32_t LEARN_QUIET_MS = 1800000;
static constexpr uint8_t LEARN_SLOTS = 4;
static constexpr uint32_t STORE_RETRY_MS = 60000;
// Allow about 300 mm/h plus two tips for timing variation between packets.
static constexpr uint32_t RAIN_MARGIN_TIPS = 2;
static constexpr uint32_t RAIN_MS_PER_TIP = 3000;
// How often counters and radio status are published.
static constexpr uint32_t STATS_INTERVAL_MS = 60000;

class FineOffsetWh65 : public Component, public cc1101::CC1101Listener {
 public:
  void setup() override;
  void loop() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA; }

  void on_packet(const std::vector<uint8_t> &packet, float freq_offset, float rssi, uint8_t lqi) override;

  /// Forget the learned sensor ID and start learning again (see LEARN_MIN_MS).
  /// For a battery change. Does nothing when sensor_id is fixed in the configuration.
  void relearn();

  void set_radio(cc1101::CC1101Component *radio) { this->radio_ = radio; }
  void set_sensor_id(uint8_t id) {
    this->fixed_id_ = true;
    this->id_ = id;
    this->have_id_ = true;
  }
  void set_timeout(uint32_t ms) { this->timeout_ms_ = ms; }

  void set_temperature_sensor(sensor::Sensor *s) { this->temperature_ = s; }
  void set_humidity_sensor(sensor::Sensor *s) { this->humidity_ = s; }
  void set_wind_speed_sensor(sensor::Sensor *s) { this->wind_speed_ = s; }
  void set_wind_gust_sensor(sensor::Sensor *s) { this->wind_gust_ = s; }
  void set_wind_direction_sensor(sensor::Sensor *s) { this->wind_direction_ = s; }
  void set_rain_sensor(sensor::Sensor *s) { this->rain_ = s; }
  void set_uv_index_sensor(sensor::Sensor *s) { this->uv_index_ = s; }
  void set_illuminance_sensor(sensor::Sensor *s) { this->illuminance_ = s; }
  void set_signal_strength_sensor(sensor::Sensor *s) { this->signal_strength_ = s; }
  void set_battery_low_binary_sensor(binary_sensor::BinarySensor *s) { this->battery_low_ = s; }

  void set_sensor_id_sensor(sensor::Sensor *s) { this->sensor_id_sensor_ = s; }
  void set_foreign_sensor_id_sensor(sensor::Sensor *s) { this->foreign_id_sensor_ = s; }
  void set_packets_received_sensor(sensor::Sensor *s) { this->packets_received_ = s; }
  void set_packets_rejected_sensor(sensor::Sensor *s) { this->packets_rejected_ = s; }
  void set_packets_foreign_sensor(sensor::Sensor *s) { this->packets_foreign_ = s; }
  void set_packets_other_sensor(sensor::Sensor *s) { this->packets_other_ = s; }
  void set_radio_ok_binary_sensor(binary_sensor::BinarySensor *s) { this->radio_ok_ = s; }

 protected:
  bool accept_id_(uint8_t id, uint32_t now);
  void forget_quiet_ids_(uint32_t now);
  void start_learning_(uint32_t now);
  void publish_(const fineoffset::Wh65Reading &r, float rssi);
  void publish_rain_(const fineoffset::Wh65Reading &r, uint32_t now);
  void publish_stale_();
  void publish_stats_();
  bool store_id_(uint32_t value);

  cc1101::CC1101Component *radio_{nullptr};
  ESPPreferenceObject pref_;
  bool store_pending_{false};
  uint32_t pending_value_{0};
  uint32_t last_store_ms_{0};

  bool fixed_id_{false};
  bool have_id_{false};
  uint8_t id_{0};
  struct Heard {
    uint8_t id;
    uint8_t count;
    uint32_t last_ms;
  };
  Heard heard_[LEARN_SLOTS]{};
  uint8_t heard_n_{0};
  bool have_untracked_{false};
  uint32_t last_untracked_ms_{0};
  bool learning_{false};
  uint32_t learn_start_ms_{0};
  bool warned_ambiguous_{false};
  bool heard_since_boot_{false};
  uint32_t timeout_ms_{300000};
  uint32_t last_ok_ms_{0};
  bool stale_{true};  // no current value; last_ok_ms_ is meaningful only while false
  bool warned_foreign_{false};

  struct RainSample {
    uint32_t ms;
    uint16_t tips;
    bool valid;
  };
  RainSample rain_baseline_{};
  RainSample rain_candidate_{};

  uint32_t ok_count_{0};
  uint32_t bad_check_count_{0};
  uint32_t foreign_count_{0};
  uint32_t other_family_count_{0};

  sensor::Sensor *temperature_{nullptr};
  sensor::Sensor *humidity_{nullptr};
  sensor::Sensor *wind_speed_{nullptr};
  sensor::Sensor *wind_gust_{nullptr};
  sensor::Sensor *wind_direction_{nullptr};
  sensor::Sensor *rain_{nullptr};
  sensor::Sensor *uv_index_{nullptr};
  sensor::Sensor *illuminance_{nullptr};
  sensor::Sensor *signal_strength_{nullptr};
  binary_sensor::BinarySensor *battery_low_{nullptr};

  sensor::Sensor *sensor_id_sensor_{nullptr};
  sensor::Sensor *foreign_id_sensor_{nullptr};
  sensor::Sensor *packets_received_{nullptr};
  sensor::Sensor *packets_rejected_{nullptr};
  sensor::Sensor *packets_foreign_{nullptr};
  sensor::Sensor *packets_other_{nullptr};
  binary_sensor::BinarySensor *radio_ok_{nullptr};
};

}  // namespace esphome::fineoffset_wh65
