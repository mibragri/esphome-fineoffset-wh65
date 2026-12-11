// SPDX-License-Identifier: GPL-2.0-or-later
#include "fineoffset_wh65.h"

#include <cmath>

#include "esphome/core/hal.h"
#include "esphome/core/helpers.h"
#include "esphome/core/log.h"

namespace esphome::fineoffset_wh65 {

static const char *const TAG = "fineoffset_wh65";

// Stored learned ID: bit 8 marks it valid, bits 0-7 hold the ID. 0 means none.
static constexpr uint32_t STORED_VALID = 0x100;

using fineoffset::Wh65Reading;
using fineoffset::Wh65Result;

void FineOffsetWh65::setup() {
  this->pref_ = global_preferences->make_preference<uint32_t>(fnv1_hash("fineoffset_wh65_sensor_id"), true);
  if (!this->fixed_id_) {
    uint32_t stored = 0;
    if (this->pref_.load(&stored) && (stored & STORED_VALID)) {
      this->id_ = uint8_t(stored & 0xff);
      this->have_id_ = true;
      ESP_LOGI(TAG, "Using learned sensor ID 0x%02X", this->id_);
    }
  }
  this->set_interval("stats", STATS_INTERVAL_MS, [this]() { this->publish_stats_(); });
}

void FineOffsetWh65::loop() {
  if (this->stale_)
    return;
  if (millis() - this->last_ok_ms_ > this->timeout_ms_) {
    ESP_LOGW(TAG, "No valid packet from sensor 0x%02X for %u s, values now unknown", this->id_,
             (unsigned) (this->timeout_ms_ / 1000));
    this->publish_stale_();
  }
}

void FineOffsetWh65::dump_config() {
  ESP_LOGCONFIG(TAG, "Fine Offset WH65:");
  if (this->fixed_id_) {
    ESP_LOGCONFIG(TAG, "  Sensor ID: 0x%02X (fixed in the configuration)", this->id_);
  } else if (this->have_id_) {
    ESP_LOGCONFIG(TAG, "  Sensor ID: 0x%02X (learned)", this->id_);
  } else {
    ESP_LOGCONFIG(TAG, "  Sensor ID: not learned yet (%u matching packets needed)", (unsigned) LEARN_PACKETS);
  }
  ESP_LOGCONFIG(TAG, "  Timeout: %u s", (unsigned) (this->timeout_ms_ / 1000));
}

void FineOffsetWh65::relearn() {
  if (this->fixed_id_) {
    ESP_LOGW(TAG, "Relearn ignored: sensor_id 0x%02X is fixed in the configuration", this->id_);
    return;
  }
  ESP_LOGI(TAG, "Forgetting sensor ID 0x%02X; learning the next sensor heard %u times in a row", this->id_,
           (unsigned) LEARN_PACKETS);
  this->have_id_ = false;
  this->candidate_count_ = 0;
  this->store_id_(false);
  this->publish_stale_();
  if (this->sensor_id_sensor_ != nullptr)
    this->sensor_id_sensor_->publish_state(NAN);
}

void FineOffsetWh65::store_id_(bool valid) {
  uint32_t value = valid ? (STORED_VALID | this->id_) : 0;
  this->pref_.save(&value);
  global_preferences->sync();
}

// The ID is learned once and kept across restarts. It never changes on its own:
// a different ID is counted and shown as foreign, even while our sensor is silent,
// so a neighbour's or a spoofed array cannot take over. After a battery change the
// user calls relearn().
bool FineOffsetWh65::accept_id_(uint8_t id) {
  if (this->have_id_)
    return id == this->id_;
  if (this->candidate_count_ > 0 && id == this->candidate_id_) {
    this->candidate_count_++;
  } else {
    this->candidate_id_ = id;
    this->candidate_count_ = 1;
  }
  if (this->candidate_count_ < LEARN_PACKETS) {
    ESP_LOGD(TAG, "Learning: sensor 0x%02X heard %u of %u times", id, (unsigned) this->candidate_count_,
             (unsigned) LEARN_PACKETS);
    return false;
  }
  this->id_ = id;
  this->have_id_ = true;
  this->store_id_(true);
  ESP_LOGI(TAG, "Learned sensor ID 0x%02X", id);
  return true;
}

void FineOffsetWh65::on_packet(const std::vector<uint8_t> &packet, float freq_offset, float rssi, uint8_t lqi) {
  Wh65Reading r;
  const Wh65Result res = fineoffset::decode_wh65(packet.data(), packet.size(), r);
  switch (res) {
    case Wh65Result::OK:
      break;
    case Wh65Result::WRONG_FAMILY:
      this->other_family_count_++;
      ESP_LOGV(TAG, "Other family 0x%02X, rssi %.0f dBm", packet.empty() ? 0 : packet[0], rssi);
      return;
    case Wh65Result::BAD_CRC:
    case Wh65Result::BAD_SUM:
      this->bad_check_count_++;
      ESP_LOGD(TAG, "Checksum error (%u so far), rssi %.0f dBm, lqi %u", (unsigned) this->bad_check_count_, rssi, lqi);
      return;
    case Wh65Result::TOO_SHORT:
      this->bad_check_count_++;
      ESP_LOGD(TAG, "Short packet: %u bytes", (unsigned) packet.size());
      return;
  }
  if (!this->accept_id_(r.id)) {
    if (this->have_id_) {
      this->foreign_count_++;
      ESP_LOGD(TAG, "Ignored sensor 0x%02X (ours is 0x%02X), rssi %.0f dBm", r.id, this->id_, rssi);
      if (this->foreign_id_sensor_ != nullptr)
        this->foreign_id_sensor_->publish_state(r.id);
      if (this->stale_ && !this->warned_foreign_) {
        ESP_LOGW(TAG, "Sensor 0x%02X is silent while 0x%02X is heard; after a battery change use relearn", this->id_,
                 r.id);
        this->warned_foreign_ = true;  // once per silent period
      }
    }
    return;
  }
  this->ok_count_++;
  if (this->stale_) {
    ESP_LOGI(TAG, "Receiving sensor 0x%02X, rssi %.0f dBm, freq offset %.1f kHz", r.id, rssi, freq_offset / 1000.0f);
    if (this->sensor_id_sensor_ != nullptr)
      this->sensor_id_sensor_->publish_state(r.id);
  }
  this->last_ok_ms_ = millis();
  this->stale_ = false;
  this->warned_foreign_ = false;
  ESP_LOGD(TAG, "0x%02X: %.1f C %u%% wind %.2f gust %.2f m/s dir %u rain %.1f mm uv %u lux %.0f bat %s rssi %.0f",
           r.id, r.temperature_c, r.humidity, r.wind_speed_ms, r.gust_ms, r.wind_dir_deg, r.rain_mm, r.uv_index,
           r.light_lux, r.battery_low ? "low" : "ok", rssi);
  this->publish_(r, rssi);
}

void FineOffsetWh65::publish_(const Wh65Reading &r, float rssi) {
  auto pub = [](sensor::Sensor *s, bool valid, float value) {
    if (s != nullptr)
      s->publish_state(valid ? value : NAN);
  };
  pub(this->temperature_, r.has_temperature, r.temperature_c);
  pub(this->humidity_, r.has_humidity, r.humidity);
  pub(this->wind_speed_, r.has_wind_speed, r.wind_speed_ms);
  pub(this->wind_gust_, r.has_gust, r.gust_ms);
  pub(this->wind_direction_, r.has_wind_dir, r.wind_dir_deg);
  pub(this->rain_, true, r.rain_mm);
  pub(this->uv_index_, r.has_uv, r.uv_index);
  pub(this->illuminance_, r.has_light, r.light_lux);
  pub(this->signal_strength_, true, rssi);
  if (this->battery_low_ != nullptr)
    this->battery_low_->publish_state(r.battery_low);
}

void FineOffsetWh65::publish_stale_() {
  this->stale_ = true;
  for (sensor::Sensor *s : {this->temperature_, this->humidity_, this->wind_speed_, this->wind_gust_,
                            this->wind_direction_, this->rain_, this->uv_index_, this->illuminance_,
                            this->signal_strength_}) {
    if (s != nullptr)
      s->publish_state(NAN);
  }
  if (this->battery_low_ != nullptr)
    this->battery_low_->invalidate_state();
}

void FineOffsetWh65::publish_stats_() {
  if (this->radio_ok_ != nullptr && this->radio_ != nullptr)
    this->radio_ok_->publish_state(!this->radio_->is_failed());
  if (this->packets_received_ != nullptr)
    this->packets_received_->publish_state(this->ok_count_);
  if (this->packets_rejected_ != nullptr)
    this->packets_rejected_->publish_state(this->bad_check_count_);
  if (this->packets_foreign_ != nullptr)
    this->packets_foreign_->publish_state(this->foreign_count_);
  if (this->packets_other_ != nullptr)
    this->packets_other_->publish_state(this->other_family_count_);
}

}  // namespace esphome::fineoffset_wh65
