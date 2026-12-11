// Verbatim copy of fineoffset_WH24_callback() from rtl_433, src/devices/fineoffset.c,
// lines 308-451 at commit 1900be5a1 (2026-11-25), used only as the test oracle.
//   Copyright (C) 2017 Tommy Vestermark
//   Enhanced (C) 2019 Christian W. Zuckschwerdt <zany@triq.net>
// GPL-2.0-or-later, see LICENSE. Do not edit; replace it when updating the oracle.

#define MODEL_WH24 24 /* internal identifier for model WH24, family code is always 0x24 */
#define MODEL_WH65 65 /* internal identifier for model WH65, family code is always 0x24 */
#define MODEL_WS69 69 /* internal identifier for model WS69, family code is always 0x24 */
static int fineoffset_WH24_callback(r_device *decoder, bitbuffer_t *bitbuffer)
{
    data_t *data;
    uint8_t const preamble[] = {0xAA, 0x2D, 0xD4}; // part of preamble and sync word
    uint8_t b[17 + 8]; // aligned packet data, 17 bytes general, 25 bytes for WS69
    unsigned bit_offset;
    int type;

    // Validate package, WH24 nominal size is 196 bit periods, WH65 is 209 bit periods, WS69 is 260 bits.
    if (bitbuffer->bits_per_row[0] < 190 || bitbuffer->bits_per_row[0] > 268) {
        decoder_logf(decoder, 1, __func__, "wrong package size %u", bitbuffer->bits_per_row[0]);
        return DECODE_ABORT_LENGTH;
    }

    // Find a data package and extract data buffer
    bit_offset = bitbuffer_search(bitbuffer, 0, 0, preamble, sizeof(preamble) * 8) + sizeof(preamble) * 8;
    if (bit_offset + 17 * 8 > bitbuffer->bits_per_row[0]) { // Did not find a big enough package
        decoder_logf_bitbuffer(decoder, 1, __func__, bitbuffer, "short package. Header index: %u", bit_offset);
        return DECODE_ABORT_LENGTH;
    }

    // Classification heuristics
    if (bitbuffer->bits_per_row[0] - bit_offset - 17 * 8 < 8) {
        if (bit_offset < 61) {
            type = MODEL_WH24; // nominal 3 bits postamble
        }
        else {
            type = MODEL_WH65;
        }
    }
    else {
        type = MODEL_WH65; // nominal 12 bits postamble
    }
    if (bitbuffer->bits_per_row[0] > 215) { // minimum 27*8=216
        // we could also check the extra 6 bytes plus crc and sum.
        type = MODEL_WS69; // nominal 260 bits
    }

    bitbuffer_extract_bytes(bitbuffer, 0, bit_offset, b, 25 * 8);

    decoder_logf_bitrow(decoder, 1, __func__, b, 25 * 8, "Raw @ bit_offset [%u]", bit_offset);

    if (b[0] != 0x24) { // Check for family code 0x24
        decoder_logf(decoder, 1, __func__, "unknown family code: 0x%02x", b[0]);
        return DECODE_FAIL_SANITY;
    }

    // Verify checksum, same as other FO Stations: Reverse 1Wire CRC (poly 0x131)
    uint8_t crc = crc8(b, 16, 0x31, 0x00);
    uint8_t sum = add_bytes(b, 16);
    if (crc != 0 || sum != b[16]) {
        decoder_logf(decoder, 1, __func__, "Checksum error: %02x %02x", crc, sum);
        return DECODE_FAIL_MIC;
    }

    float pressure_hpa = -1.0f;
    if (type == MODEL_WS69) {
        int pressure_raw = b[17] << 16 | b[18] << 8 | b[19]; // 0x01ffff if invalid

        uint8_t p_crc = crc8(b, 24, 0x31, 0x00);
        uint8_t p_sum = add_bytes(b, 24);
        if (p_crc != 0 || p_sum != b[24]) {
            decoder_logf(decoder, 1, __func__, "Checksum error in pressure: %02x %02x", p_crc, p_sum);
        } else if (pressure_raw < 0x01ffff) {
            pressure_hpa = pressure_raw * 0.01f;
        }
    }

    // Decode data
    int id              = b[1];                      // changes on battery change
    int wind_dir        = b[2] | (b[3] & 0x80) << 1; // range 0-359 deg, 0x1ff if invalid
    int low_battery     = (b[3] & 0x08) >> 3;
    int temp_raw        = (b[3] & 0x07) << 8 | b[4]; // 0x7ff if invalid
    float temperature   = (temp_raw - 400) * 0.1f; // range -40.0-60.0 C
    int humidity        = b[5];                      // 0xff if invalid
    int wind_speed_raw  = b[6] | (b[3] & 0x10) << 4; // 0x1ff if invalid
    float wind_speed_factor, rain_cup_count;
    // Wind speed factor is 1.12 m/s (1.19 per specs?) for WH24, 0.51 m/s for WH65
    // Rain cup each count is 0.3mm for WH24, 0.01inch (0.254mm) for WH65
    if (type == MODEL_WH24) { // WH24
        wind_speed_factor = 1.12f;
        rain_cup_count = 0.3f;
    } else { // WH65
        wind_speed_factor = 0.51f;
        rain_cup_count = 0.254f;
    }
    // Wind speed is scaled by 8, wind speed = raw / 8 * 1.12 m/s (0.51 for WH65)
    float wind_speed_ms = wind_speed_raw * 0.125f * wind_speed_factor;
    int gust_speed_raw  = b[7];             // 0xff if invalid
    // Wind gust is unscaled, multiply by wind speed factor 1.12 m/s
    float gust_speed_ms = gust_speed_raw * wind_speed_factor;
    int rainfall_raw    = b[8] << 8 | b[9]; // rain tip counter
    float rainfall_mm   = rainfall_raw * rain_cup_count; // each tip is 0.3mm / 0.254mm
    int uv_raw          = b[10] << 8 | b[11];               // range 0-20000, 0xffff if invalid
    int light_raw       = b[12] << 16 | b[13] << 8 | b[14]; // 0xffffff if invalid
    double light_lux     = light_raw * 0.1; // range 0.0-300000.0lux
    // Light = value/10 ; Watts/m Sqr. = Light/683 ;  Lux to W/m2 = Lux/126

    // UV value   UVI
    // 0-432      0
    // 433-851    1
    // 852-1210   2
    // 1211-1570  3
    // 1571-2017  4
    // 2018-2450  5
    // 2451-2761  6
    // 2762-3100  7
    // 3101-3512  8
    // 3513-3918  9
    // 3919-4277  10
    // 4278-4650  11
    // 4651-5029  12
    // >=5230     13
    int uvi_upper[] = {432, 851, 1210, 1570, 2017, 2450, 2761, 3100, 3512, 3918, 4277, 4650, 5029};
    int uv_index   = 0;
    while (uv_index < 13 && uvi_upper[uv_index] < uv_raw) ++uv_index;

    /* clang-format off */
    data = data_make(
            "model",            "",                 DATA_COND, type == MODEL_WH24,  DATA_STRING, "Fineoffset-WH24",
            "model",            "",                 DATA_COND, type == MODEL_WH65, DATA_STRING, "Fineoffset-WH65B",
            "model",            "",                 DATA_COND, type == MODEL_WS69,  DATA_STRING, "Fineoffset-WS69",
            "id",               "ID",               DATA_INT,  id,
            "battery_ok",       "Battery",          DATA_INT,  !low_battery,
            "temperature_C",    "Temperature",      DATA_COND, temp_raw != 0x7ff, DATA_FORMAT, "%.1f C", DATA_DOUBLE, temperature,
            "humidity",         "Humidity",         DATA_COND, humidity != 0xff, DATA_FORMAT, "%u %%", DATA_INT, humidity,
            "pressure_hPa",     "Pressure",         DATA_COND, pressure_hpa >= 0, DATA_FORMAT, "%.2f hPa", DATA_DOUBLE, pressure_hpa,
            "wind_dir_deg",     "Wind direction",   DATA_COND, wind_dir != 0x1ff, DATA_INT, wind_dir,
            "wind_avg_m_s",     "Wind speed",       DATA_COND, wind_speed_raw != 0x1ff, DATA_FORMAT, "%.1f m/s", DATA_DOUBLE, wind_speed_ms,
            "wind_max_m_s",     "Gust speed",       DATA_COND, gust_speed_raw != 0xff, DATA_FORMAT, "%.1f m/s", DATA_DOUBLE, gust_speed_ms,
            "rain_mm",          "Rainfall",         DATA_FORMAT, "%.1f mm", DATA_DOUBLE, rainfall_mm,
            "uv",               "UV",               DATA_COND, uv_raw != 0xffff, DATA_INT, uv_raw,
            "uvi",              "UV Index",         DATA_COND, uv_raw != 0xffff, DATA_FORMAT, "%.0f", DATA_DOUBLE, (double)uv_index,
            "light_lux",        "Light",            DATA_COND, light_raw != 0xffffff, DATA_FORMAT, "%.1f lux", DATA_DOUBLE, light_lux,
            "mic",              "Integrity",        DATA_STRING, "CRC",
            NULL);
    /* clang-format on */

    decoder_output_data(decoder, data);
    return 1;
}
