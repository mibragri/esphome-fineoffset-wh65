// SPDX-License-Identifier: GPL-2.0-or-later
// Flow tests for FineOffsetWh65 with stand-in ESPHome headers (tests/stubs).
//
// Expected behaviour comes from the README contract (learn after three packets,
// keep the ID across restarts, never switch on its own, values unknown after
// `timeout`), the send interval of about 16 s and the payload layout from
// rtl_433 fineoffset.c (lines 248-278), not from the implementation.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>

#include "fineoffset_wh65.h"

namespace esphome {
uint32_t g_now = 1000;
std::vector<std::string> g_log;
PrefStore g_prefs;
static Preferences g_preferences_instance;
Preferences *global_preferences = &g_preferences_instance;
}  // namespace esphome

using namespace esphome;
using fineoffset_wh65::FineOffsetWh65;

static int failures = 0;
#define CHECK(cond)                                                \
  do {                                                             \
    if (!(cond)) {                                                 \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);  \
      ++failures;                                                  \
    }                                                              \
  } while (0)

static constexpr uint32_t SEND_INTERVAL_MS = 16000;  // rtl_433: "a package each ~16 s"
static constexpr uint32_t TIMEOUT_MS = 300000;

// A WH65 payload per rtl_433's layout: FF II DD VT TT HH WW GG RR RR UU UU LL LL LL CC BB.
struct Fields {
  uint8_t id = 0x5A;
  uint16_t temp_raw = 600;  // (600 - 400) / 10 = 20.0 C
  uint8_t humidity = 60;
  uint8_t gust = 10;
  uint16_t rain = 100;
  bool battery_low = false;
};
static std::vector<uint8_t> packet(const Fields &f) {
  std::vector<uint8_t> b = {0x24,
                            f.id,
                            90,
                            uint8_t((f.battery_low ? 0x08 : 0) | (f.temp_raw >> 8)),
                            uint8_t(f.temp_raw),
                            f.humidity,
                            16,
                            f.gust,
                            uint8_t(f.rain >> 8),
                            uint8_t(f.rain),
                            0,
                            100,
                            0,
                            0x10,
                            0,
                            0,
                            0};
  b[15] = fineoffset::crc8(b.data(), 15, 0x31, 0);
  b[16] = fineoffset::add_bytes(b.data(), 16);
  return b;
}
static std::vector<uint8_t> packet_from(uint8_t id) {
  Fields f;
  f.id = id;
  return packet(f);
}

struct Rig {
  sensor::Sensor temp, hum, wind, gust, dir, rain, uv, lux, rssi, active, foreign, received, rejected, foreign_n,
      other;
  binary_sensor::BinarySensor bat, radio_ok;
  cc1101::CC1101Component radio;
  std::unique_ptr<FineOffsetWh65> c{new FineOffsetWh65};
  explicit Rig(int fixed_id = -1) {
    c->set_timeout(TIMEOUT_MS);
    if (fixed_id >= 0)
      c->set_sensor_id(uint8_t(fixed_id));
    c->set_radio(&radio);
    c->set_temperature_sensor(&temp);
    c->set_humidity_sensor(&hum);
    c->set_wind_speed_sensor(&wind);
    c->set_wind_gust_sensor(&gust);
    c->set_wind_direction_sensor(&dir);
    c->set_rain_sensor(&rain);
    c->set_uv_index_sensor(&uv);
    c->set_illuminance_sensor(&lux);
    c->set_signal_strength_sensor(&rssi);
    c->set_battery_low_binary_sensor(&bat);
    c->set_sensor_id_sensor(&active);
    c->set_foreign_sensor_id_sensor(&foreign);
    c->set_packets_received_sensor(&received);
    c->set_packets_rejected_sensor(&rejected);
    c->set_packets_foreign_sensor(&foreign_n);
    c->set_packets_other_sensor(&other);
    c->set_radio_ok_binary_sensor(&radio_ok);
    c->setup();
  }
  // One packet after the regular send interval, then a loop pass.
  void rx(const std::vector<uint8_t> &p) {
    g_now += SEND_INTERVAL_MS;
    c->on_packet(p, 1500.0f, -80.0f, 40);
    c->loop();
  }
  void idle(uint32_t ms) {
    g_now += ms;
    c->loop();
  }
  void stats() {
    for (auto &i : c->intervals)
      if (i.name == "stats")
        i.fn();
  }
};

static void fresh_start() {
  g_prefs = PrefStore{};
  g_log.clear();
  g_now = 1000;
}
static int log_count(const char *needle) {
  int n = 0;
  for (auto &l : g_log)
    n += l.find(needle) != std::string::npos;
  return n;
}

int main() {
  {  // Learning needs three packets in a row from one ID; nothing is published before.
    fresh_start();
    Rig r;
    r.rx(packet_from(0x5A));
    r.rx(packet_from(0x5A));
    CHECK(r.temp.hist.empty());
    r.rx(packet_from(0x5A));
    CHECK(r.temp.hist.size() == 1 && r.temp.state == 20.0f);
    CHECK(r.active.state == 0x5A);
    CHECK(g_prefs.syncs == 1);
  }
  {  // A different ID in between restarts the count.
    fresh_start();
    Rig r;
    r.rx(packet_from(0x5A));
    r.rx(packet_from(0x5A));
    r.rx(packet_from(0x11));
    r.rx(packet_from(0x5A));
    r.rx(packet_from(0x5A));
    CHECK(r.temp.hist.empty());
    r.rx(packet_from(0x5A));
    CHECK(r.temp.hist.size() == 1 && r.active.state == 0x5A);
  }
  {  // Restart: the learned ID is kept; a neighbour heard first is ignored, ours counts at once.
    fresh_start();
    {
      Rig r;
      for (int i = 0; i < 3; ++i)
        r.rx(packet_from(0x5A));
    }
    Rig r2;  // new instance, same preference store: a reboot
    for (int i = 0; i < 5; ++i)
      r2.rx(packet_from(0x11));
    CHECK(r2.temp.hist.empty());
    CHECK(r2.foreign.state == 0x11);
    r2.rx(packet_from(0x5A));
    CHECK(r2.temp.hist.size() == 1 && r2.active.state == 0x5A);
  }
  {  // No automatic switch: ours silent beyond the timeout, another array keeps sending.
    fresh_start();
    Rig r;
    for (int i = 0; i < 3; ++i)
      r.rx(packet_from(0x5A));
    size_t published = r.temp.hist.size();
    for (int i = 0; i < 60; ++i)  // 16 minutes of a foreign array
      r.rx(packet_from(0x11));
    CHECK(std::isnan(r.temp.state));                // ours went unknown after the timeout
    CHECK(r.temp.hist.size() == published + 1);     // only that NaN, no foreign value
    CHECK(r.active.state == 0x5A);
    r.stats();
    CHECK(r.foreign_n.state == 60);
    CHECK(log_count("after a battery change use relearn") == 1);  // once per silent period
  }
  {  // Relearn after a battery change: forget, then learn the new ID and keep it.
    fresh_start();
    Rig r;
    for (int i = 0; i < 3; ++i)
      r.rx(packet_from(0x5A));
    r.c->relearn();
    CHECK(std::isnan(r.temp.state) && std::isnan(r.active.state) && !r.bat.has_state);
    for (int i = 0; i < 3; ++i)
      r.rx(packet_from(0x77));
    CHECK(r.active.state == 0x77 && r.temp.state == 20.0f);
    Rig r2;  // after a reboot the new ID is still the one
    r2.rx(packet_from(0x77));
    CHECK(r2.temp.state == 20.0f);
  }
  {  // Fixed sensor_id: only that ID, relearn does nothing, nothing is stored.
    fresh_start();
    Rig r(0x5A);
    r.rx(packet_from(0x11));
    r.rx(packet_from(0x11));
    r.rx(packet_from(0x11));
    CHECK(r.temp.hist.empty());
    r.rx(packet_from(0x5A));
    CHECK(r.temp.state == 20.0f);
    r.c->relearn();
    CHECK(g_prefs.data.empty() && g_prefs.syncs == 0);
    r.rx(packet_from(0x5A));
    CHECK(r.temp.state == 20.0f);
  }
  {  // Timeout: every value unknown, including the battery state.
    fresh_start();
    Rig r;
    Fields f;
    f.battery_low = false;
    for (int i = 0; i < 3; ++i)
      r.rx(packet(f));
    CHECK(r.bat.has_state && !r.bat.state);
    r.idle(TIMEOUT_MS - SEND_INTERVAL_MS);  // just inside
    CHECK(r.temp.state == 20.0f);
    r.idle(SEND_INTERVAL_MS + 1);  // just past
    CHECK(std::isnan(r.temp.state) && std::isnan(r.gust.state) && std::isnan(r.rain.state));
    CHECK(!r.bat.has_state);
    r.rx(packet(f));  // back
    CHECK(r.temp.state == 20.0f && r.bat.has_state);
  }
  {  // Clock wrap after 49.7 days: no false timeout, real timeout still detected.
    fresh_start();
    Rig r;
    g_now = 0xFFFFFFFFu - 50000;
    for (int i = 0; i < 3; ++i)
      r.rx(packet_from(0x5A));  // the last one 2 s before the wrap
    CHECK(g_now > 0xFFFF0000u);
    r.idle(60000);  // now past the wrap
    CHECK(g_now < 100000);
    CHECK(r.temp.state == 20.0f);
    r.idle(TIMEOUT_MS);
    CHECK(std::isnan(r.temp.state));
  }
  {  // A packet accepted exactly at millis() == 0 still starts the timeout.
    fresh_start();
    Rig r;
    g_now = 0u - 3 * SEND_INTERVAL_MS;
    for (int i = 0; i < 3; ++i)
      r.rx(packet_from(0x5A));
    CHECK(g_now == 0);
    r.idle(TIMEOUT_MS + 1);
    CHECK(std::isnan(r.temp.state));
  }
  {  // Missing and out-of-range fields are published as unknown, not as numbers.
    fresh_start();
    Rig r;
    Fields f;
    f.temp_raw = 0x7ff;  // rtl_433: 0x7ff if invalid
    f.humidity = 0xff;   // rtl_433: 0xff if invalid
    for (int i = 0; i < 3; ++i)
      r.rx(packet(f));
    CHECK(std::isnan(r.temp.state) && std::isnan(r.hum.state) && r.gust.state > 0);
    f.temp_raw = 1001;  // 60.1 C, above rtl_433's documented -40.0..60.0
    f.humidity = 101;
    r.rx(packet(f));
    CHECK(std::isnan(r.temp.state) && std::isnan(r.hum.state));
  }
  {  // Counters and radio status are published by the stats interval.
    fresh_start();
    Rig r;
    for (int i = 0; i < 3; ++i)
      r.rx(packet_from(0x5A));
    r.rx(packet_from(0x11));
    std::vector<uint8_t> bad = packet_from(0x5A);
    bad[6] ^= 0x01;
    r.rx(bad);
    std::vector<uint8_t> other = packet_from(0x5A);
    other[0] = 0x30;
    r.rx(other);
    r.stats();
    CHECK(r.received.state == 1);  // the packet that completes learning; the two before it do not count
    CHECK(r.rejected.state == 1);
    CHECK(r.foreign_n.state == 1);
    CHECK(r.other.state == 1);
    CHECK(r.radio_ok.has_state && r.radio_ok.state);
    r.radio.mark_failed();
    r.stats();
    CHECK(!r.radio_ok.state);
  }
  if (failures) {
    std::printf("%d check(s) failed\n", failures);
    return 1;
  }
  std::printf("component: all checks passed\n");
  return 0;
}
