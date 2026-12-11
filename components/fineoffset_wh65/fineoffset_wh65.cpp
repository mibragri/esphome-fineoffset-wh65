// SPDX-License-Identifier: GPL-2.0-or-later
#include "fineoffset_wh65.h"

#include <cmath>

#include "esphome/core/hal.h"
#include "esphome/core/log.h"

namespace esphome::fineoffset_wh65 {

static const char *const TAG = "fineoffset_wh65";

using fineoffset::Wh65Reading;
using fineoffset::Wh65Result;

void FineOffsetWh65::setup() {
  // Until the first valid packet every value is unknown, not zero.
  this->publish_stale_();
}

void FineOffsetWh65::loop() {
  if (this->stale_ || this->last_ok_ms_ == 0)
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
    ESP_LOGCONFIG(TAG, "  Sensor ID: 0x%02X (fixed)", this->id_);
  } else {
    ESP_LOGCONFIG(TAG, "  Sensor ID: learned from the first valid packet");
  }
  ESP_LOGCONFIG(TAG, "  Timeout: %u s", (unsigned) (this->timeout_ms_ / 1000));
}

bool FineOffsetWh65::accept_id_(uint8_t id, uint32_t now) {
  if (this->fixed_id_)
    return id == this->id_;
  if (!this->have_id_) {
    this->have_id_ = true;
    this->id_ = id;
    ESP_LOGI(TAG, "Learned sensor ID 0x%02X", id);
    return true;
  }
  if (id == this->id_)
    return true;
  // A different ID while ours is silent for longer than the timeout: most
  // likely our sensor after a battery change. While ours is alive, it is a
  // neighbour's sensor and ignored.
  if (this->last_ok_ms_ == 0 || now - this->last_ok_ms_ > this->timeout_ms_) {
    ESP_LOGW(TAG, "Sensor ID changed 0x%02X -> 0x%02X (battery change?)", this->id_, id);
    this->id_ = id;
    return true;
  }
  return false;
}

void FineOffsetWh65::on_packet(const std::vector<uint8_t> &packet, float freq_offset, float rssi, uint8_t lqi) {
  Wh65Reading r;
  const Wh65Result res = fineoffset::decode_wh65(packet.data(), packet.size(), r);
  switch (res) {
    case Wh65Result::OK:
      break;
    case Wh65Result::WRONG_FAMILY:
      this->other_family_++;
      ESP_LOGV(TAG, "Other family 0x%02X, rssi %.0f dBm", packet.empty() ? 0 : packet[0], rssi);
      return;
    case Wh65Result::BAD_CRC:
    case Wh65Result::BAD_SUM:
      this->crc_errors_++;
      ESP_LOGD(TAG, "Checksum error (%u so far), rssi %.0f dBm, lqi %u", (unsigned) this->crc_errors_, rssi, lqi);
      return;
    case Wh65Result::TOO_SHORT:
      ESP_LOGD(TAG, "Short packet: %u bytes", (unsigned) packet.size());
      return;
  }
  const uint32_t now = millis();
  if (!this->accept_id_(r.id, now)) {
    this->foreign_count_++;
    ESP_LOGD(TAG, "Ignored sensor 0x%02X (ours is 0x%02X), rssi %.0f dBm", r.id, this->id_, rssi);
    return;
  }
  this->ok_count_++;
  this->last_ok_ms_ = now;
  if (this->stale_)
    ESP_LOGI(TAG, "Receiving sensor 0x%02X, rssi %.0f dBm, freq offset %.1f kHz", r.id, rssi, freq_offset / 1000.0f);
  this->stale_ = false;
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
}

}  // namespace esphome::fineoffset_wh65
