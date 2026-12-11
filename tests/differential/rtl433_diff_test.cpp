// SPDX-License-Identifier: GPL-2.0-or-later
// Differential and generated-input test: wh65_decode.h against rtl_433's own
// WH24/WH65 callback (rtl433_wh24_callback.inc, unchanged). The frames are fed
// to rtl_433 the way it sees a WH65 on air (preamble, 2D D4, payload,
// 12-bit postamble), so it classifies them as WH65.
//
// Expected differences, by design:
// - values outside the ranges rtl_433 documents are reported by rtl_433 but
//   are missing in the port (wh65_decode.h header);
// - nothing else.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>

#include "rtl433_shim.h"
#include "rtl433_wh24_callback.inc"
#include "../../components/fineoffset_wh65/wh65_decode.h"

static int fails = 0, accepted = 0, rejected = 0;
static std::mt19937 rng(12345);  // fixed seed: reproducible

static int run_rtl(const uint8_t *p, data_t **out) {
  bitbuffer_t bb{};
  unsigned pos = 0;
  auto put = [&](uint32_t v, unsigned n) {
    for (unsigned i = 0; i < n; ++i, ++pos)
      if ((v >> (n - 1 - i)) & 1)
        bb.bb[0][pos / 8] |= 0x80 >> (pos % 8);
  };
  put(0xA, 4);
  for (int i = 0; i < 5; ++i)
    put(0xAA, 8);
  put(0x2D, 8);
  put(0xD4, 8);
  for (int i = 0; i < 17; ++i)
    put(p[i], 8);
  put(0x201, 12);
  bb.bits_per_row[0] = pos;
  r_device dev;
  int rc = fineoffset_WH24_callback(&dev, &bb);
  *out = dev.out;
  return rc;
}

static bool near(double a, double b) { return std::fabs(a - b) < 1e-3 * std::max(1.0, std::fabs(b)); }

// Documented ranges, rtl_433 fineoffset.c lines 381-407; humidity: physical limit.
static bool in_range(const std::string &key, double v) {
  if (key == "temperature_C")
    return v >= -40.0 - 1e-6 && v <= 60.0 + 1e-6;
  if (key == "humidity")
    return v <= 100;
  if (key == "wind_dir_deg")
    return v <= 359;
  if (key == "uv" || key == "uvi")
    return true;  // judged together below
  if (key == "light_lux")
    return v <= 300000.0 + 1e-3;
  return true;
}

static void compare(const uint8_t *p, const char *what) {
  data_t *d = nullptr;
  int rc = run_rtl(p, &d);
  fineoffset::Wh65Reading r;
  auto res = fineoffset::decode_wh65(p, 17, r);
  bool rtl_ok = rc == 1, port_ok = res == fineoffset::Wh65Result::OK;
  if (rtl_ok != port_ok) {
    std::printf("FAIL accept mismatch (%s): rtl %d port %d\n", what, rc, (int) res);
    ++fails;
    delete d;
    return;
  }
  if (!rtl_ok) {
    ++rejected;
    return;
  }
  ++accepted;
  auto chk = [&](const char *key, bool has, double val, bool range_ok = true) {
    bool rhas = d->num.count(key);
    bool expect_has = rhas && range_ok && in_range(key, rhas ? d->num[key] : 0);
    if (expect_has != has || (has && !near(d->num[key], val))) {
      std::printf("FAIL %s (%s): rtl %s=%g port has=%d val=%g\n", key, what, rhas ? "set" : "absent",
                  rhas ? d->num[key] : 0.0, has, val);
      ++fails;
    }
  };
  if (d->str["model"] != "Fineoffset-WH65B") {
    std::printf("FAIL model %s (%s)\n", d->str["model"].c_str(), what);
    ++fails;
  }
  const bool uv_ok = d->num.count("uv") && d->num["uv"] <= 20000;
  chk("id", true, r.id);
  chk("battery_ok", true, !r.battery_low);
  chk("temperature_C", r.has_temperature, r.temperature_c);
  chk("humidity", r.has_humidity, r.humidity);
  chk("wind_dir_deg", r.has_wind_dir, r.wind_dir_deg);
  chk("wind_avg_m_s", r.has_wind_speed, r.wind_speed_ms);
  chk("wind_max_m_s", r.has_gust, r.gust_ms);
  chk("rain_mm", true, r.rain_mm);
  chk("uv", r.has_uv, r.uv_raw, uv_ok);
  chk("uvi", r.has_uv, r.uv_index, uv_ok);
  chk("light_lux", r.has_light, r.light_lux);
  delete d;
}

static void seal(uint8_t *b) {
  b[15] = fineoffset::crc8(b, 15, 0x31, 0);
  b[16] = fineoffset::add_bytes(b, 16);
}

int main() {
  uint8_t p[17];
  for (int n = 0; n < 200000; ++n) {  // family 0x24, valid checksums, random fields
    for (auto &x : p)
      x = uint8_t(rng());
    p[0] = 0x24;
    seal(p);
    compare(p, "valid-random");
  }
  for (int n = 0; n < 200000; ++n) {  // fully random: mostly rejected by both
    for (auto &x : p)
      x = uint8_t(rng());
    compare(p, "random");
  }
  for (int n = 0; n < 200000; ++n) {  // right family, random check bytes
    for (auto &x : p)
      x = uint8_t(rng());
    p[0] = 0x24;
    compare(p, "family-only");
  }
  for (int n = 0; n < 2000; ++n) {  // single- and double-bit errors of valid frames
    for (auto &x : p)
      x = uint8_t(rng());
    p[0] = 0x24;
    seal(p);
    for (int i = 0; i < 136; ++i) {
      uint8_t q[17];
      std::memcpy(q, p, 17);
      q[i / 8] ^= 0x80 >> (i % 8);
      compare(q, "1bit");
      int j = int(rng() % 136);
      if (j != i) {
        q[j / 8] ^= 0x80 >> (j % 8);
        compare(q, "2bit");
      }
    }
  }
  for (unsigned uv = 0; uv <= 0xffff; ++uv) {  // every UV raw value
    uint8_t q[17] = {0x24, 1, 0, 0, 0, 0, 0, 0, 0, 0, uint8_t(uv >> 8), uint8_t(uv), 0, 0, 0, 0, 0};
    seal(q);
    compare(q, "uv-sweep");
  }
  for (unsigned t = 0; t < 0x800; ++t) {  // every temperature raw value
    uint8_t q[17] = {0x24, 1, 0, uint8_t(t >> 8), uint8_t(t), 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    seal(q);
    compare(q, "temp-sweep");
  }
  {  // longer buffers (a WS69 sends 25 bytes): the port uses the first 17
    uint8_t q[25];
    for (auto &x : q)
      x = uint8_t(rng());
    q[0] = 0x24;
    seal(q);
    fineoffset::Wh65Reading a, b;
    bool same = fineoffset::decode_wh65(q, 25, a) == fineoffset::decode_wh65(q, 17, b) && a.id == b.id &&
                a.rain_raw == b.rain_raw;
    if (!same) {
      std::printf("FAIL long buffer\n");
      ++fails;
    }
  }
  for (size_t len = 0; len < 17; ++len) {  // short buffers never read past the end (ASan)
    uint8_t *h = new uint8_t[len ? len : 1];
    for (size_t i = 0; i < len; ++i)
      h[i] = 0x24;
    fineoffset::Wh65Reading r;
    if (fineoffset::decode_wh65(len ? h : nullptr, len, r) != fineoffset::Wh65Result::TOO_SHORT) {
      std::printf("FAIL short %zu\n", len);
      ++fails;
    }
    delete[] h;
  }
  std::printf("differential: accepted=%d rejected=%d fails=%d\n", accepted, rejected, fails);
  return fails != 0;
}
