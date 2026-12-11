// SPDX-License-Identifier: GPL-2.0-or-later
// Host tests for wh65_decode.h. Inputs are the example payloads in the rtl_433
// source comment (fineoffset.c, commit 1900be5a1, lines 248-258) and payloads
// built from its field layout (lines 261-278). Expected values: for the WH24
// example from rtl_433's printed reading; for the WH65 example rtl_433 prints
// none, so they are worked out by hand from the layout; documented ranges from
// lines 381-407. tests/differential compares against rtl_433's own code.
#include <cmath>
#include <cstdio>
#include <cstring>

#include "../components/fineoffset_wh65/wh65_decode.h"

using namespace fineoffset;

static int failures = 0;
#define CHECK(cond)                                                     \
  do {                                                                  \
    if (!(cond)) {                                                      \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);       \
      ++failures;                                                       \
    }                                                                   \
  } while (0)
static bool near(float a, float b) { return std::fabs(a - b) < 0.001f; }

// rtl_433 example "The WH65 sends the same data ...": payload after 2d d4.
static const uint8_t WH65_EXAMPLE[17] = {0x24, 0x50, 0x67, 0xe2, 0x87, 0x41, 0x00, 0x00, 0x00,
                                         0x01, 0x00, 0x02, 0x00, 0x00, 0x00, 0x8c, 0x14};
// rtl_433 example for WH24; its comment gives the decoded reading:
// id 191, temp 11.8 C, humidity 78 %, wind_dir 266, wind 1.12 m/s, gust 2.24 m/s, rain 22.2 mm
// (wind and rain there with WH24 factors 1.12 and 0.3).
static const uint8_t WH24_EXAMPLE[17] = {0x24, 0xbf, 0x0a, 0xe2, 0x06, 0x4e, 0x08, 0x02, 0x00,
                                         0x4a, 0x00, 0x01, 0x00, 0x00, 0x00, 0x8f, 0x07};

static void seal(uint8_t *b) {  // fill CRC and sum for constructed payloads
  b[15] = crc8(b, 15, 0x31, 0x00);
  b[16] = add_bytes(b, 16);
}

int main() {
  {  // WH65 example: every field
    Wh65Reading r;
    CHECK(decode_wh65(WH65_EXAMPLE, 17, r) == Wh65Result::OK);
    CHECK(r.id == 0x50);
    CHECK(!r.battery_low);
    CHECK(r.has_temperature && near(r.temperature_c, 24.7f));
    CHECK(r.has_humidity && r.humidity == 65);
    CHECK(r.has_wind_dir && r.wind_dir_deg == 359);
    CHECK(r.has_wind_speed && near(r.wind_speed_ms, 0.0f));
    CHECK(r.has_gust && near(r.gust_ms, 0.0f));
    CHECK(r.rain_raw == 1 && near(r.rain_mm, 0.254f));
    CHECK(r.has_uv && r.uv_raw == 2 && r.uv_index == 0);
    CHECK(r.has_light && near(r.light_lux, 0.0f));
  }
  {  // WH24 example: fields independent of the model match rtl_433's reading,
     // wind and rain carry the WH65 factors by design.
    Wh65Reading r;
    CHECK(decode_wh65(WH24_EXAMPLE, 17, r) == Wh65Result::OK);
    CHECK(r.id == 191);
    CHECK(near(r.temperature_c, 11.8f));
    CHECK(r.humidity == 78);
    CHECK(r.wind_dir_deg == 266);
    CHECK(near(r.wind_speed_ms, 1.12f / 1.12f * 0.51f));  // raw 8: 8/8 * 0.51
    CHECK(near(r.gust_ms, 2.24f / 1.12f * 0.51f));        // raw 2: 2 * 0.51
    CHECK(r.rain_raw == 74 && near(r.rain_mm, 74 * 0.254f));
  }
  {  // rejections
    Wh65Reading r;
    CHECK(decode_wh65(WH65_EXAMPLE, 16, r) == Wh65Result::TOO_SHORT);
    uint8_t b[17];
    std::memcpy(b, WH65_EXAMPLE, 17);
    b[0] = 0x30;
    CHECK(decode_wh65(b, 17, r) == Wh65Result::WRONG_FAMILY);
    for (int byte = 1; byte < 16; ++byte) {  // any single-bit error in data or CRC
      for (int bit = 0; bit < 8; ++bit) {
        std::memcpy(b, WH65_EXAMPLE, 17);
        b[byte] ^= uint8_t(1 << bit);
        CHECK(decode_wh65(b, 17, r) == Wh65Result::BAD_CRC);
      }
    }
    std::memcpy(b, WH65_EXAMPLE, 17);
    b[16] ^= 0x01;
    CHECK(decode_wh65(b, 17, r) == Wh65Result::BAD_SUM);
  }
  {  // high bits and invalid markers
    uint8_t b[17] = {0x24, 0x07, 0xff, 0x9f, 0xff, 0xff, 0xff, 0xff, 0xff,
                     0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0, 0};
    seal(b);  // b[3]=0x9f: dir bit 8, wind bit 8, low battery, temp 0x7ff
    Wh65Reading r;
    CHECK(decode_wh65(b, 17, r) == Wh65Result::OK);
    CHECK(r.battery_low);
    CHECK(!r.has_wind_dir && !r.has_temperature && !r.has_humidity);
    CHECK(!r.has_wind_speed && !r.has_gust && !r.has_uv && !r.has_light);
    CHECK(r.rain_raw == 0xffff);
  }
  {  // wind and gust scaling: 9-bit average, 8-bit gust
    uint8_t b[17] = {0x24, 0x01, 0x00, 0x10 | 0x02, 0x58, 50, 0x20, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    seal(b);  // wind raw 0x120 = 288, gust 10, temp raw 0x258 = 600
    Wh65Reading r;
    CHECK(decode_wh65(b, 17, r) == Wh65Result::OK);
    CHECK(near(r.wind_speed_ms, 288 * 0.125f * 0.51f));
    CHECK(near(r.gust_ms, 5.1f));
    CHECK(near(r.temperature_c, 20.0f));
  }
  {  // negative temperature
    uint8_t b[17] = {0x24, 0x01, 0x00, 0x01, 0x2c, 90, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    seal(b);  // temp raw 0x12c = 300 -> -10.0
    Wh65Reading r;
    CHECK(decode_wh65(b, 17, r) == Wh65Result::OK);
    CHECK(near(r.temperature_c, -10.0f));
  }
  {  // Light and UV with distinct bytes: tells scale and byte order apart (LL LL LL, UU UU big-endian)
    uint8_t b[17] = {0x24, 0x01, 0, 0, 0x58, 50, 0, 0, 0, 0, 0x07, 0xD0, 0x01, 0x23, 0x45, 0, 0};
    seal(b);  // light raw 0x012345 = 74565 -> 7456.5 lx; uv raw 0x07D0 = 2000 -> UVI 4 (1571-2017)
    Wh65Reading r;
    CHECK(decode_wh65(b, 17, r) == Wh65Result::OK);
    CHECK(r.has_light && near(r.light_lux, 7456.5f));
    CHECK(r.has_uv && r.uv_raw == 2000 && r.uv_index == 4);
  }
  {  // Battery flag is bit 3 of byte 3 alone (rtl_433: low_battery = (b[3] & 0x08) >> 3)
    uint8_t b[17] = {0x24, 0x01, 0, 0x08 | 0x02, 0x58, 50, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    seal(b);
    Wh65Reading r;
    CHECK(decode_wh65(b, 17, r) == Wh65Result::OK && r.battery_low && near(r.temperature_c, 20.0f));
    b[3] = 0x04 | 0x02;  // temperature bits only
    seal(b);
    CHECK(decode_wh65(b, 17, r) == Wh65Result::OK && !r.battery_low);
  }
  {  // Documented ranges (rtl_433 lines 381-407): inside is a value, outside is missing
    Wh65Reading r;
    uint8_t b[17];
    auto make = [&](uint16_t temp_raw, uint8_t hum, uint16_t dir, uint16_t uv, uint32_t light) {
      uint8_t v[17] = {0x24, 0x01, uint8_t(dir), uint8_t((dir & 0x100) >> 1 | (temp_raw >> 8)), uint8_t(temp_raw),
                       hum, 0, 0, 0, 0, uint8_t(uv >> 8), uint8_t(uv), uint8_t(light >> 16), uint8_t(light >> 8),
                       uint8_t(light), 0, 0};
      std::memcpy(b, v, 17);
      seal(b);
      return decode_wh65(b, 17, r) == Wh65Result::OK;
    };
    CHECK(make(0, 0, 0, 0, 0) && r.has_temperature && near(r.temperature_c, -40.0f) && r.has_humidity);
    CHECK(make(1000, 100, 359, 20000, 3000000));
    CHECK(r.has_temperature && near(r.temperature_c, 60.0f) && r.has_humidity && r.humidity == 100);
    CHECK(r.has_wind_dir && r.wind_dir_deg == 359 && r.has_uv && r.has_light && near(r.light_lux, 300000.0f));
    CHECK(make(1001, 101, 360, 20001, 3000001));
    CHECK(!r.has_temperature && !r.has_humidity && !r.has_wind_dir && !r.has_uv && !r.has_light);
  }
  {  // UV index table edges (rtl_433 table)
    CHECK(uv_index_from_raw(0) == 0);
    CHECK(uv_index_from_raw(432) == 0);
    CHECK(uv_index_from_raw(433) == 1);
    CHECK(uv_index_from_raw(5029) == 12);
    CHECK(uv_index_from_raw(5030) == 13);
  }
  if (failures) {
    std::printf("%d check(s) failed\n", failures);
    return 1;
  }
  std::printf("all checks passed\n");
  return 0;
}
