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
  uint32_t stored = 0;
  const bool have_stored = this->pref_.load(&stored) && (stored & STORED_VALID);
  if (this->fixed_id_) {
    // A pin replaces any learned ID; clear it so removing the pin later starts afresh.
    if (have_stored)
      this->store_id_(0);
  } else if (have_stored) {
    this->id_ = uint8_t(stored & 0xff);
    this->have_id_ = true;
    ESP_LOGI(TAG, "Using learned sensor ID 0x%02X", this->id_);
  }
  if (this->have_id_ && this->sensor_id_sensor_ != nullptr)
    this->sensor_id_sensor_->publish_state(this->id_);
  this->set_interval("stats", STATS_INTERVAL_MS, [this]() { this->publish_stats_(); });
}

void FineOffsetWh65::loop() {
  const uint32_t now = millis();
  if (this->store_pending_ && now - this->last_store_ms_ >= STORE_RETRY_MS) {
    if (this->store_id_(this->pending_value_))
      ESP_LOGI(TAG, "Sensor ID storage retry succeeded");
  }
  if (this->stale_)
    return;
  if (now - this->last_ok_ms_ > this->timeout_ms_) {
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
    ESP_LOGCONFIG(TAG, "  Sensor ID: 0x%02X (%s)", this->id_, this->store_pending_ ? "RAM only" : "learned");
  } else {
    ESP_LOGCONFIG(TAG, "  Sensor ID: not learned yet (needs %u packets, %u s, no other ID for %u s)",
                  (unsigned) LEARN_PACKETS, (unsigned) (LEARN_MIN_MS / 1000), (unsigned) (LEARN_QUIET_MS / 1000));
  }
  ESP_LOGCONFIG(TAG, "  Timeout: %u s", (unsigned) (this->timeout_ms_ / 1000));
}

void FineOffsetWh65::relearn() {
  if (this->fixed_id_) {
    ESP_LOGW(TAG, "Relearn ignored: sensor_id 0x%02X is fixed in the configuration", this->id_);
    return;
  }
  if (this->have_id_) {
    ESP_LOGI(TAG, "Restarting learning after sensor ID 0x%02X", this->id_);
  } else {
    ESP_LOGI(TAG, "Restarting learning");
  }
  this->have_id_ = false;
  this->learning_ = false;
  this->have_untracked_ = false;
  this->rain_baseline_ = {};
  this->rain_candidate_ = {};
  this->warned_ambiguous_ = false;  // warn once per learning attempt, not per window
  this->store_id_(0);
  this->publish_stale_();
  if (this->sensor_id_sensor_ != nullptr)
    this->sensor_id_sensor_->publish_state(NAN);
  if (this->foreign_id_sensor_ != nullptr)
    this->foreign_id_sensor_->publish_state(NAN);
}

void FineOffsetWh65::start_learning_(uint32_t now) {
  this->learning_ = true;
  this->learn_start_ms_ = now;
  this->heard_n_ = 0;
}

bool FineOffsetWh65::store_id_(uint32_t value) {
  if (this->pref_.save(&value) && global_preferences->sync()) {
    this->store_pending_ = false;
    return true;
  }
  // Only retry the latest request, whether it sets or clears the ID.
  this->store_pending_ = true;
  this->pending_value_ = value;
  this->last_store_ms_ = millis();
  if (value == 0) {
    ESP_LOGE(TAG, "Could not clear stored sensor ID. An old ID may return after restart. Retrying in 60 s");
  } else {
    ESP_LOGE(TAG, "Could not store sensor ID 0x%02X. Kept in RAM only until restart unless a retry succeeds. "
                  "Retrying every 60 s",
             unsigned(value & 0xff));
  }
  return false;
}

// Drops IDs not heard for LEARN_QUIET_MS.
void FineOffsetWh65::forget_quiet_ids_(uint32_t now) {
  if (this->have_untracked_ && now - this->last_untracked_ms_ > LEARN_QUIET_MS)
    this->have_untracked_ = false;
  uint8_t kept = 0;
  for (uint8_t i = 0; i < this->heard_n_; ++i) {
    if (now - this->heard_[i].last_ms <= LEARN_QUIET_MS)
      this->heard_[kept++] = this->heard_[i];
  }
  this->heard_n_ = kept;
}

// The ID is learned once and kept across restarts after a successful save and sync.
// It never changes on its own:
// a different ID is counted and shown as foreign, even while our sensor is silent,
// so a neighbour's or a spoofed array cannot take over. While learning, an ID is
// taken only if no other ID was heard for LEARN_QUIET_MS; with two arrays in range
// nothing is learned and both show up, so the user can set sensor_id.
// After a battery change the user calls relearn().
bool FineOffsetWh65::accept_id_(uint8_t id, uint32_t now) {
  if (this->have_id_)
    return id == this->id_;
  if (!this->learning_)
    this->start_learning_(now);
  this->forget_quiet_ids_(now);
  Heard *heard = nullptr;
  for (uint8_t i = 0; i < this->heard_n_; ++i) {
    if (this->heard_[i].id == id)
      heard = &this->heard_[i];
  }
  if (heard == nullptr && this->heard_n_ < LEARN_SLOTS) {
    heard = &this->heard_[this->heard_n_++];
    *heard = {id, 0, now};
  }
  if (heard != nullptr) {
    if (heard->count < 255)
      heard->count++;
    heard->last_ms = now;
  } else {
    this->have_untracked_ = true;
    this->last_untracked_ms_ = now;
  }
  if (this->have_untracked_ || this->heard_n_ > 1) {
    for (uint8_t i = 0; i < this->heard_n_; ++i) {
      if (this->heard_[i].id != id && this->foreign_id_sensor_ != nullptr) {
        this->foreign_id_sensor_->publish_state(this->heard_[i].id);
        break;
      }
    }
    if (!this->warned_ambiguous_) {
      ESP_LOGW(TAG, "Learning: sensors 0x%02X and 0x%02X%s heard; cannot tell which is yours. Set sensor_id.",
               this->heard_[0].id, this->heard_[0].id == id && this->heard_n_ > 1 ? this->heard_[1].id : id,
               this->heard_n_ > 2 ? " and more" : "");
      this->warned_ambiguous_ = true;
    }
    return false;
  }
  if (heard->count < LEARN_PACKETS || now - this->learn_start_ms_ < LEARN_MIN_MS) {
    ESP_LOGD(TAG, "Learning: sensor 0x%02X heard %u times in %u s", id, (unsigned) heard->count,
             (unsigned) ((now - this->learn_start_ms_) / 1000));
    return false;
  }
  this->id_ = id;
  this->have_id_ = true;
  this->learning_ = false;
  if (this->store_id_(STORED_VALID | id))
    ESP_LOGI(TAG, "Learned sensor ID 0x%02X", id);
  if (this->foreign_id_sensor_ != nullptr)
    this->foreign_id_sensor_->publish_state(NAN);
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
  const uint32_t now = millis();
  if (!this->accept_id_(r.id, now)) {
    this->foreign_count_++;  // valid packets not used: other IDs, and every packet while learning
    if (this->have_id_) {
      ESP_LOGD(TAG, "Ignored sensor 0x%02X (ours is 0x%02X), rssi %.0f dBm", r.id, this->id_, rssi);
      if (this->foreign_id_sensor_ != nullptr)
        this->foreign_id_sensor_->publish_state(r.id);
      if (this->stale_ && this->heard_since_boot_ && !this->warned_foreign_) {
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
  this->last_ok_ms_ = now;
  this->stale_ = false;
  this->heard_since_boot_ = true;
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
  if (this->rain_ != nullptr)
    this->publish_rain_(r, this->last_ok_ms_);
  pub(this->uv_index_, r.has_uv, r.uv_index);
  pub(this->illuminance_, r.has_light, r.light_lux);
  pub(this->signal_strength_, true, rssi);
  if (this->battery_low_ != nullptr)
    this->battery_low_->publish_state(r.battery_low);
}

void FineOffsetWh65::publish_rain_(const Wh65Reading &r, uint32_t now) {
  auto plausible = [&](const RainSample &from) {
    const uint16_t delta = uint16_t(r.rain_raw - from.tips);  // counter wraps at 65536
    return from.valid && delta <= RAIN_MARGIN_TIPS + (now - from.ms) / RAIN_MS_PER_TIP;
  };
  const RainSample current{now, r.rain_raw, true};
  // Prefer continuity with the accepted total over a single outlier.
  if (!plausible(this->rain_baseline_)) {
    if (!plausible(this->rain_candidate_)) {
      this->rain_candidate_ = current;
      return;
    }
    if (this->rain_baseline_.valid) {
      ESP_LOGW(TAG, "Confirmed rain counter change from %u to %u tips", this->rain_baseline_.tips, r.rain_raw);
      // Report both readings of a confirmed reset, but never a provisional drop.
      if (this->rain_candidate_.tips < this->rain_baseline_.tips && this->rain_candidate_.tips != r.rain_raw)
        this->rain_->publish_state(this->rain_candidate_.tips * 0.254f);
    }
  }
  this->rain_candidate_ = {};
  this->rain_baseline_ = current;
  this->rain_->publish_state(r.rain_mm);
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
  if (this->radio_ok_ != nullptr)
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
