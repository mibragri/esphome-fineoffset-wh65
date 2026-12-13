// SPDX-License-Identifier: GPL-2.0-or-later
// Flow tests for FineOffsetWh65 with stand-in ESPHome headers (tests/stubs).
//
// Expected behaviour comes from the README contract (an ID is learned once it
// was heard at least three times, learning has run three minutes, and no other
// ID was heard in the last 30 minutes; it is kept across restarts and never
// switched on its own; values become unknown after `timeout`), the send
// interval of about 16 s and the payload layout from rtl_433 fineoffset.c
// (lines 248-278), not from the implementation.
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

static int checks = 0, failures = 0;
#define CHECK(cond)                                                \
  do {                                                             \
    ++checks;                                                      \
    if (!(cond)) {                                                 \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);  \
      ++failures;                                                  \
    }                                                              \
  } while (0)

static constexpr uint32_t SEND_INTERVAL_MS = 16000;  // rtl_433: "a package each ~16 s"
static constexpr uint32_t TIMEOUT_MS = 300000;
// README: one ID alone for three minutes. With a packet every 16 s the 13th
// packet is the first at or past 180 s after the first one.
static constexpr int PACKETS_TO_LEARN = 13;
static constexpr uint32_t QUIET_MS = 1800000;  // README: no other ID in the last 30 minutes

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
    c->dump_config();
  }
  // One packet after the regular send interval, then a loop pass.
  void rx(const std::vector<uint8_t> &p) {
    g_now += SEND_INTERVAL_MS;
    c->on_packet(p, 1500.0f, -80.0f, 40);
    c->loop();
  }
  void rain_packet(uint16_t tips) {
    Fields f;
    f.rain = tips;
    rx(packet(f));
  }
  void learn(uint8_t id) {
    for (int i = 0; i < PACKETS_TO_LEARN; ++i)
      rx(packet_from(id));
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
  {  // One ID alone for three minutes is learned; nothing is published before.
    fresh_start();
    Rig r;
    for (int i = 0; i < PACKETS_TO_LEARN - 1; ++i)
      r.rx(packet_from(0x5A));
    CHECK(r.temp.hist.empty());
    r.rx(packet_from(0x5A));
    CHECK(r.temp.hist.size() == 1 && r.temp.state == 20.0f);
    CHECK(r.active.state == 0x5A);
    CHECK(g_prefs.syncs == 1);
  }
  {  // Two arrays alternating for an hour: nothing learned, both visible, one warning.
    fresh_start();
    Rig r;
    for (int i = 0; i < 225; ++i)
      r.rx(packet_from(i % 2 ? 0x11 : 0x5A));
    CHECK(r.temp.hist.empty());
    CHECK(std::isnan(r.active.state));
    CHECK(r.foreign.state == 0x11 || r.foreign.state == 0x5A);
    r.stats();
    CHECK(r.foreign_n.state == 225 && r.received.state == 0);
    CHECK(log_count("cannot tell which is yours") == 1);
    CHECK(log_count("sensors 0x5A and 0x11 heard") == 1);  // the warning names both IDs
  }
  {  // Ours lossy (2 of 3 packets lost), neighbour clean: still nothing learned.
    fresh_start();
    Rig r;
    for (int i = 0; i < 225; ++i) {
      if (i % 3 == 0)
        r.rx(packet_from(0x5A));
      r.rx(packet_from(0x11));
    }
    CHECK(r.temp.hist.empty() && std::isnan(r.active.state));
  }
  {  // A neighbour heard once, then gone: ours is learned 30 minutes after the neighbour's last packet.
    fresh_start();
    Rig r;
    r.rx(packet_from(0x11));
    uint32_t neighbour_at = g_now;
    CHECK(std::isnan(r.foreign.state));
    r.rx(packet_from(0x5A));
    CHECK(r.foreign.state == 0x11);  // the other ID is shown while undecided
    while (g_now + SEND_INTERVAL_MS - neighbour_at <= QUIET_MS)
      r.rx(packet_from(0x5A));
    CHECK(r.temp.hist.empty());  // still within 30 minutes of the neighbour
    r.rx(packet_from(0x5A));
    CHECK(r.active.state == 0x5A && r.temp.state == 20.0f);
    CHECK(std::isnan(r.foreign.state));
  }
  {  // A neighbour heard only every four minutes: never learned, however strong ours is.
    fresh_start();
    Rig r;
    for (int i = 0; i < 450; ++i)  // two hours
      r.rx(packet_from(i % 15 == 7 ? 0x11 : 0x5A));
    CHECK(r.temp.hist.empty() && std::isnan(r.active.state));
  }
  {  // At least three packets: a weak link heard twice in four minutes is not learned yet.
    fresh_start();
    Rig r;
    r.rx(packet_from(0x5A));
    r.idle(200000);
    r.rx(packet_from(0x5A));
    CHECK(r.temp.hist.empty());
    r.rx(packet_from(0x5A));
    CHECK(r.active.state == 0x5A);
  }
  {  // More IDs than slots: nothing learned; once they are gone for 30 minutes ours is.
    fresh_start();
    Rig r;
    g_now = 0u - 150 * SEND_INTERVAL_MS;  // wrap during the quiet period
    for (int round = 0; round < 20; ++round)
      for (uint8_t id : {0x5A, 0x11, 0x22, 0x33, 0x44, 0x55})
        r.rx(packet_from(id));
    CHECK(r.temp.hist.empty() && std::isnan(r.active.state));
    // At 230 the last tracked competitor (117) has expired, but 119 blocks through 231.
    for (int i = 120; i <= 231; ++i) {
      r.rx(packet_from(0x5A));
      CHECK(r.temp.hist.empty() && std::isnan(r.active.state) && g_prefs.saves == 0);
    }
    r.rx(packet_from(0x5A));  // index 232
    CHECK(r.active.state == 0x5A && g_prefs.syncs == 1);
  }
  {  // An untracked ID blocks at exactly 30 minutes, but relearn clears the sighting.
    fresh_start();
    Rig r;
    for (uint8_t id : {0x5A, 0x11, 0x22, 0x33, 0x44})
      r.rx(packet_from(id));
    r.rx(packet_from(0x5A));
    r.idle(QUIET_MS - 2 * SEND_INTERVAL_MS);
    r.rx(packet_from(0x5A));
    CHECK(std::isnan(r.active.state));
    for (uint8_t id : {0x11, 0x22, 0x33, 0x44})
      r.rx(packet_from(id));  // refresh the untracked sighting just before relearn
    r.c->relearn();
    r.learn(0x77);
    CHECK(r.active.state == 0x77);
  }
  {  // relearn() while learning with two arrays: starts over and may warn again.
    fresh_start();
    Rig r;
    r.rx(packet_from(0x5A));
    r.rx(packet_from(0x11));
    CHECK(log_count("cannot tell which is yours") == 1);
    r.c->relearn();
    r.rx(packet_from(0x22));
    r.rx(packet_from(0x33));
    CHECK(log_count("cannot tell which is yours") == 2);
    r.c->relearn();
    r.learn(0x77);  // the earlier IDs are forgotten: one ID alone is learned in three minutes
    CHECK(r.active.state == 0x77);
  }
  {  // Restart: the learned ID is kept and shown at once; a neighbour heard first is ignored.
    fresh_start();
    {
      Rig r;
      r.learn(0x5A);
    }
    g_log.clear();
    Rig r2;  // new instance, same preference store: a reboot
    CHECK(r2.active.state == 0x5A);  // shown before any packet
    for (int i = 0; i < 5; ++i)
      r2.rx(packet_from(0x11));
    CHECK(r2.temp.hist.empty());
    CHECK(r2.foreign.state == 0x11);
    CHECK(log_count("after a battery change use relearn") == 0);  // not "silent": not heard yet since boot
    r2.rx(packet_from(0x5A));
    CHECK(r2.temp.hist.size() == 1);
  }
  for (bool fail_sync : {false, true}) {  // Neither save nor sync failure confirms a learned ID.
    fresh_start();
    g_now = 0u - PACKETS_TO_LEARN * SEND_INTERVAL_MS - 30000;
    g_prefs.fail_save = !fail_sync;
    g_prefs.fail_sync = fail_sync;
    Rig r;
    r.learn(0x5A);
    CHECK(log_count("E Could not store sensor ID 0x5A") == 1 && log_count("only until restart") == 1);
    CHECK(log_count("I Learned sensor ID") == 0);
    CHECK(g_prefs.data.empty() && g_prefs.saves == 1);
    CHECK(r.active.state == 0x5A && r.temp.state == 20.0f);
    Rig before_retry;
    CHECK(std::isnan(before_retry.active.state));
    r.rx(packet_from(0x11));
    CHECK(r.temp.hist.size() == 1 && r.foreign.state == 0x11);
    g_prefs.fail_save = g_prefs.fail_sync = false;
    r.idle(59999 - SEND_INTERVAL_MS);
    CHECK(g_prefs.saves == 1 && g_prefs.data.empty());
    r.idle(1);
    CHECK(g_prefs.saves == 2 && !g_prefs.data.empty());
    r.idle(60000);
    CHECK(g_prefs.saves == 2 && log_count("I Sensor ID storage retry succeeded") == 1);
    Rig reboot;
    CHECK(reboot.active.state == 0x5A);
  }
  {  // A failed clear is retried even while stale, with a minute between attempts.
    fresh_start();
    Rig r;
    r.learn(0x5A);
    g_prefs.fail_sync = true;
    r.c->relearn();
    CHECK(std::isnan(r.active.state) && log_count("E Could not clear stored sensor ID") == 1);
    Rig before_retry;
    CHECK(before_retry.active.state == 0x5A);
    r.idle(60000);
    CHECK(g_prefs.saves == 3);
    g_prefs.fail_sync = false;
    r.idle(59999);
    CHECK(g_prefs.saves == 3);
    r.idle(1);
    CHECK(g_prefs.saves == 4 && log_count("I Sensor ID storage retry succeeded") == 1);
    Rig after_retry;
    CHECK(std::isnan(after_retry.active.state));
  }
  {  // A pin stays active while clearing an earlier ID is retried.
    fresh_start();
    Rig original;
    original.learn(0x11);
    g_prefs.fail_save = true;
    Rig pinned(0x5A);
    CHECK(pinned.active.state == 0x5A && log_count("E Could not clear stored sensor ID") == 1);
    g_prefs.fail_save = false;
    pinned.idle(60000);
    Rig unpinned;
    CHECK(std::isnan(unpinned.active.state));
  }
  {  // Relearning supersedes a pending write. A failed load looks like an empty store.
    fresh_start();
    Rig r;
    g_prefs.fail_save = true;
    r.learn(0x5A);
    g_prefs.fail_save = false;
    r.c->relearn();
    r.idle(60000);
    CHECK(g_prefs.saves == 2);
    r.learn(0x77);
    g_prefs.fail_load = true;
    Rig unreadable;
    CHECK(std::isnan(unreadable.active.state));
    g_prefs.fail_load = false;
    Rig readable;
    CHECK(readable.active.state == 0x77);
  }
  {  // Sensor ID 0x00 is a valid ID, also after a restart.
    fresh_start();
    {
      Rig r;
      r.learn(0x00);
      CHECK(r.active.state == 0x00 && r.temp.state == 20.0f);
    }
    Rig r2;
    r2.rx(packet_from(0x00));
    CHECK(r2.temp.state == 20.0f);
  }
  {  // No automatic switch: ours silent beyond the timeout, another array keeps sending.
    fresh_start();
    Rig r;
    r.learn(0x5A);
    size_t published = r.temp.hist.size();
    for (int i = 0; i < 60; ++i)  // 16 minutes of a foreign array
      r.rx(packet_from(0x11));
    CHECK(std::isnan(r.temp.state));             // ours went unknown after the timeout
    CHECK(r.temp.hist.size() == published + 1);  // only that NaN, no foreign value
    CHECK(r.active.state == 0x5A);
    CHECK(log_count("after a battery change use relearn") == 1);  // once per silent period
    r.rx(packet_from(0x5A));                                     // ours back
    for (int i = 0; i < 25; ++i)
      r.rx(packet_from(0x11));  // silent again past the timeout
    CHECK(log_count("after a battery change use relearn") == 2);
  }
  {  // Relearn after a battery change: forget, learn the new ID, keep it.
    fresh_start();
    Rig r;
    r.learn(0x5A);
    r.c->relearn();
    CHECK(std::isnan(r.temp.state) && std::isnan(r.active.state) && !r.bat.has_state);
    r.learn(0x77);
    CHECK(r.active.state == 0x77 && r.temp.state == 20.0f && std::isnan(r.foreign.state));
    Rig r2;  // after a reboot the new ID is still the one
    r2.rx(packet_from(0x77));
    CHECK(r2.temp.state == 20.0f);
  }
  {  // A restart between relearn and the new learn does not bring the old ID back.
    fresh_start();
    {
      Rig r;
      r.learn(0x5A);
      r.c->relearn();
    }
    Rig r2;
    CHECK(std::isnan(r2.active.state));
    r2.rx(packet_from(0x5A));
    CHECK(r2.temp.hist.empty());  // learning again, not accepted at once
  }
  {  // Fixed sensor_id: only that ID, relearn does nothing, an earlier learned ID is cleared.
    fresh_start();
    {
      Rig learned;
      learned.learn(0x33);
    }
    Rig r(0x5A);
    CHECK(r.active.state == 0x5A);
    r.rx(packet_from(0x33));
    r.rx(packet_from(0x11));
    CHECK(r.temp.hist.empty());
    r.rx(packet_from(0x5A));
    CHECK(r.temp.state == 20.0f);
    int syncs = g_prefs.syncs;
    r.c->relearn();
    CHECK(g_prefs.syncs == syncs);
    r.rx(packet_from(0x5A));
    CHECK(r.temp.state == 20.0f);
    Rig unpinned;  // the pin removed later: learning starts afresh, 0x33 is not back
    unpinned.rx(packet_from(0x33));
    CHECK(unpinned.temp.hist.empty() && std::isnan(unpinned.active.state));
  }
  {  // Timeout: every value unknown, including the battery state.
    fresh_start();
    Rig r;
    r.learn(0x5A);
    CHECK(r.bat.has_state && !r.bat.state);
    r.idle(TIMEOUT_MS - SEND_INTERVAL_MS);  // just inside
    CHECK(r.temp.state == 20.0f);
    r.idle(SEND_INTERVAL_MS + 1);  // just past
    CHECK(std::isnan(r.temp.state) && std::isnan(r.gust.state) && std::isnan(r.rain.state));
    CHECK(!r.bat.has_state);
    r.rx(packet_from(0x5A));  // back
    CHECK(r.temp.state == 20.0f && r.bat.has_state);
  }
  {  // Clock wrap after 49.7 days: no false timeout, real timeout still detected.
    fresh_start();
    Rig r;
    g_now = 0xFFFFFFFFu - (PACKETS_TO_LEARN * SEND_INTERVAL_MS + 2000);
    r.learn(0x5A);  // the last packet 2 s before the wrap
    CHECK(g_now > 0xFFFF0000u);
    r.idle(60000);  // now past the wrap
    CHECK(g_now < 100000);
    CHECK(r.temp.state == 20.0f);
    r.idle(TIMEOUT_MS);
    CHECK(std::isnan(r.temp.state));
  }
  {  // Learning across the clock wrap, and a packet accepted exactly at millis() == 0.
    fresh_start();
    Rig r;
    g_now = 0u - PACKETS_TO_LEARN * SEND_INTERVAL_MS;
    r.learn(0x5A);
    CHECK(g_now == 0 && r.temp.state == 20.0f);
    r.idle(TIMEOUT_MS + 1);
    CHECK(std::isnan(r.temp.state));
  }
  {  // Missing and out-of-range fields are published as unknown, not as numbers.
    fresh_start();
    Rig r;
    r.learn(0x5A);
    Fields f;
    f.temp_raw = 0x7ff;  // rtl_433: 0x7ff if invalid
    f.humidity = 0xff;   // rtl_433: 0xff if invalid
    r.rx(packet(f));
    CHECK(std::isnan(r.temp.state) && std::isnan(r.hum.state) && r.gust.state > 0);
    f.temp_raw = 1001;  // 60.1 C, above rtl_433's documented -40.0..60.0
    f.humidity = 101;
    r.rx(packet(f));
    CHECK(std::isnan(r.temp.state) && std::isnan(r.hum.state));
  }
  {  // No rain until confirmed. A lone zero or large jump must leave the total unchanged.
    fresh_start();
    Rig r(0x5A);
    r.rain_packet(999);
    CHECK(r.rain.hist.empty() && r.temp.state == 20.0f);
    r.rain_packet(1000);
    CHECK(r.rain.hist.size() == 1 && std::fabs(r.rain.state - 254.0f) < 0.001f);
    r.rain_packet(0);
    CHECK(r.rain.hist.size() == 1 && std::fabs(r.rain.state - 254.0f) < 0.001f);
    r.rain_packet(1001);
    CHECK(r.rain.hist.size() == 2 && std::fabs(r.rain.state - 254.254f) < 0.001f);
    r.rain_packet(65535);
    CHECK(r.rain.hist.size() == 2);
    r.rain_packet(1002);
    CHECK(r.rain.hist.size() == 3 && std::fabs(r.rain.state - 254.508f) < 0.001f);
    r.rain_packet(0);
    CHECK(r.rain.hist.size() == 3);
    r.rain_packet(1);
    CHECK(r.rain.hist.size() == 5 && r.rain.hist[3] == 0 && r.rain.state == 0.254f);
    CHECK(log_count("W Confirmed rain counter change") == 1);
  }
  {  // Counter and clock wrap. A timeout blanks rain but preserves the baseline.
    fresh_start();
    Rig r(0x5A);
    g_now = 0u - 3 * SEND_INTERVAL_MS;
    r.rain_packet(65534);
    r.rain_packet(65534);
    r.rain_packet(1);
    CHECK(r.rain.hist.size() == 2 && r.rain.state == 0.254f);
    r.idle(TIMEOUT_MS + 1);
    CHECK(std::isnan(r.rain.state));
    r.rain_packet(2);
    CHECK(r.rain.state == 0.508f);
  }
  {  // At 16 s, seven tips are plausible and eight are not. Replace an unconfirmed candidate.
    fresh_start();
    Rig r(0x5A);
    r.rain_packet(100);
    r.rain_packet(100);
    r.rain_packet(107);
    CHECK(r.rain.hist.size() == 2 && r.rain.state == 107 * 0.254f);
    r.rain_packet(115);
    r.rain_packet(123);
    CHECK(r.rain.hist.size() == 2);
    r.rain_packet(130);
    CHECK(r.rain.state == 130 * 0.254f);
    r.rain_packet(500);
    r.rain_packet(142);  // 12 tips in 32 s since 130, ignoring the outlier's timestamp
    CHECK(r.rain.hist.size() == 4 && r.rain.state == 142 * 0.254f);
  }
  {  // Relearning discards both baseline and candidate, even for the same ID.
    fresh_start();
    Rig r;
    r.learn(0x5A);
    r.rain_packet(100);
    r.rain_packet(99);
    r.c->relearn();
    r.learn(0x5A);
    CHECK(std::isnan(r.rain.state));
    r.rain_packet(101);
    CHECK(r.rain.state == 101 * 0.254f);
  }
  {  // Counters and radio status are published by the stats interval.
    fresh_start();
    Rig r;
    r.learn(0x5A);  // 12 packets while learning count as not used, the 13th as received
    r.rx(packet_from(0x11));
    std::vector<uint8_t> bad = packet_from(0x5A);
    bad[6] ^= 0x01;
    r.rx(bad);
    std::vector<uint8_t> other = packet_from(0x5A);
    other[0] = 0x30;
    r.rx(other);
    r.stats();
    CHECK(r.received.state == 1);
    CHECK(r.foreign_n.state == PACKETS_TO_LEARN - 1 + 1);
    CHECK(r.rejected.state == 1);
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
  std::printf("component: all %d checks passed\n", checks);
  return 0;
}
