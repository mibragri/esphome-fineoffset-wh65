// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <vector>

#include "esphome/components/binary_sensor/binary_sensor.h"
#include "esphome/components/cc1101/cc1101.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/core/component.h"
#include "wh65_decode.h"

namespace esphome::fineoffset_wh65 {

class FineOffsetWh65 : public Component, public cc1101::CC1101Listener {
 public:
  void setup() override;
  void loop() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA; }

  void on_packet(const std::vector<uint8_t> &packet, float freq_offset, float rssi, uint8_t lqi) override;

  void set_sensor_id(uint8_t id) {
    this->fixed_id_ = true;
    this->id_ = id;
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

 protected:
  bool accept_id_(uint8_t id, uint32_t now);
  void publish_(const fineoffset::Wh65Reading &r, float rssi);
  void publish_stale_();

  bool fixed_id_{false};
  bool have_id_{false};
  uint8_t id_{0};
  uint32_t timeout_ms_{300000};
  uint32_t last_ok_ms_{0};
  bool stale_{true};

  uint32_t ok_count_{0};
  uint32_t crc_errors_{0};
  uint32_t foreign_count_{0};
  uint32_t other_family_{0};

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
};

}  // namespace esphome::fineoffset_wh65
