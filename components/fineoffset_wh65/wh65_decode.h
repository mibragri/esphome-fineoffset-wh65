// SPDX-License-Identifier: GPL-2.0-or-later
//
// Fine Offset WH65 (Ecowitt 7-in-1 array) payload decoder.
//
// Port of the WH65 branch of fineoffset_WH24_callback() in rtl_433
// src/devices/fineoffset.c, commit 1900be5a1 (2026-11-25):
//   Copyright (C) 2017 Tommy Vestermark
//   Enhanced (C) 2019 Christian W. Zuckschwerdt <zany@triq.net>
// rtl_433 is licensed GPL-2.0-or-later; so is this file.
//
// Input is the 17-byte payload that follows the sync word 0x2DD4:
//   FF II DD VT TT HH WW GG RR RR UU UU LL LL LL CC BB
// The family code FF is 0x24 for WH24, WH65 and WS69 alike. rtl_433 tells
// them apart only by preamble/postamble length, which a packet-mode radio
// does not deliver. This decoder therefore always applies the WH65 factors
// (wind 0.51 m/s per count, rain 0.254 mm per tip). A WH24 array would be
// decoded with wrong wind and rain values; it is not supported.
//
// Values outside the ranges rtl_433 documents for this sensor (temperature
// -40..60 C, wind direction 0..359 deg, UV raw 0..20000, light 0..300000 lx;
// fineoffset.c lines 381-407) and humidity above 100 % are reported as
// missing rather than passed on, unlike rtl_433, which only drops the
// all-ones markers.
//
// No ESPHome dependency, so it builds in host tests.

#pragma once
#include <cstddef>
#include <cstdint>

namespace fineoffset {

constexpr size_t WH65_PAYLOAD_LEN = 17;
constexpr uint8_t WH65_FAMILY = 0x24;

enum class Wh65Result : uint8_t { OK, TOO_SHORT, WRONG_FAMILY, BAD_CRC, BAD_SUM };

struct Wh65Reading {
  uint8_t id = 0;
  bool battery_low = false;

  bool has_temperature = false;
  float temperature_c = 0;
  bool has_humidity = false;
  uint8_t humidity = 0;
  bool has_wind_dir = false;
  uint16_t wind_dir_deg = 0;
  bool has_wind_speed = false;
  float wind_speed_ms = 0;  // average
  bool has_gust = false;
  float gust_ms = 0;
  uint16_t rain_raw = 0;    // tip counter, wraps at 65535; reset only by a cold start (rtl_433 fineoffset.c:284)
  float rain_mm = 0;
  bool has_uv = false;
  uint16_t uv_raw = 0;
  uint8_t uv_index = 0;
  bool has_light = false;
  float light_lux = 0;
};

// rtl_433 crc8(): MSB first, given polynomial and init.
inline uint8_t crc8(const uint8_t *data, size_t len, uint8_t poly, uint8_t init) {
  uint8_t rem = init;
  for (size_t i = 0; i < len; ++i) {
    rem ^= data[i];
    for (int bit = 0; bit < 8; ++bit)
      rem = (rem & 0x80) ? uint8_t((rem << 1) ^ poly) : uint8_t(rem << 1);
  }
  return rem;
}

// rtl_433 add_bytes(): plain sum; callers compare the low byte.
inline uint8_t add_bytes(const uint8_t *data, size_t len) {
  unsigned sum = 0;
  for (size_t i = 0; i < len; ++i)
    sum += data[i];
  return uint8_t(sum & 0xff);
}

inline uint8_t uv_index_from_raw(uint16_t uv_raw) {
  static const uint16_t upper[] = {432, 851, 1210, 1570, 2017, 2450, 2761,
                                   3100, 3512, 3918, 4277, 4650, 5029};
  uint8_t idx = 0;
  while (idx < 13 && upper[idx] < uv_raw)
    ++idx;
  return idx;
}

inline Wh65Result decode_wh65(const uint8_t *b, size_t len, Wh65Reading &r) {
  if (len < WH65_PAYLOAD_LEN)
    return Wh65Result::TOO_SHORT;
  if (b[0] != WH65_FAMILY)
    return Wh65Result::WRONG_FAMILY;
  // CRC over 15 data bytes plus the CRC byte itself must come out 0.
  if (crc8(b, 16, 0x31, 0x00) != 0)
    return Wh65Result::BAD_CRC;
  if (add_bytes(b, 16) != b[16])
    return Wh65Result::BAD_SUM;

  r = Wh65Reading{};
  r.id = b[1];
  r.battery_low = (b[3] & 0x08) != 0;

  const uint16_t wind_dir = uint16_t(b[2] | (b[3] & 0x80) << 1);
  r.has_wind_dir = wind_dir <= 359;  // 0x1ff marks missing
  r.wind_dir_deg = wind_dir;

  const uint16_t temp_raw = uint16_t((b[3] & 0x07) << 8 | b[4]);
  r.has_temperature = temp_raw <= 1000;  // -40.0 .. 60.0 C; 0x7ff marks missing
  r.temperature_c = (int(temp_raw) - 400) * 0.1f;

  r.has_humidity = b[5] <= 100;  // 0xff marks missing
  r.humidity = b[5];

  const uint16_t wind_raw = uint16_t(b[6] | (b[3] & 0x10) << 4);
  r.has_wind_speed = wind_raw != 0x1ff;
  r.wind_speed_ms = wind_raw * 0.125f * 0.51f;

  r.has_gust = b[7] != 0xff;
  r.gust_ms = b[7] * 0.51f;

  r.rain_raw = uint16_t(b[8] << 8 | b[9]);
  r.rain_mm = r.rain_raw * 0.254f;

  r.uv_raw = uint16_t(b[10] << 8 | b[11]);
  r.has_uv = r.uv_raw <= 20000;  // 0xffff marks missing
  r.uv_index = uv_index_from_raw(r.uv_raw);

  const uint32_t light_raw = uint32_t(b[12]) << 16 | uint32_t(b[13]) << 8 | b[14];
  r.has_light = light_raw <= 3000000;  // 300000.0 lx; 0xffffff marks missing
  r.light_lux = light_raw * 0.1f;
  return Wh65Result::OK;
}

}  // namespace fineoffset
