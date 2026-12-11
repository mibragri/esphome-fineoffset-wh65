// SPDX-License-Identifier: GPL-2.0-or-later
// Minimal stand-ins for the rtl_433 infrastructure (bit_util, bitbuffer, data_make)
// so its WH24/WH65 callback can run unchanged as the oracle in rtl433_diff_test.cpp.
#pragma once
#include <cstdint>
#include <cstdarg>
#include <cstring>
#include <map>
#include <string>

enum { DECODE_ABORT_LENGTH = -1, DECODE_ABORT_EARLY = -2, DECODE_FAIL_MIC = -3, DECODE_FAIL_OTHER = -4, DECODE_FAIL_SANITY = -5 };
enum data_type_t { DATA_DATA, DATA_INT, DATA_DOUBLE, DATA_STRING, DATA_ARRAY, DATA_COUNT, DATA_FORMAT, DATA_COND };

struct data_t { std::map<std::string, double> num; std::map<std::string, std::string> str; };
struct r_device { data_t *out = nullptr; };
struct bitbuffer_t { uint16_t bits_per_row[1]; uint8_t bb[1][128]; };

// rtl_433 bit_util.c semantics
static inline uint8_t crc8(uint8_t const message[], unsigned nBytes, uint8_t polynomial, uint8_t init) {
  uint8_t remainder = init;
  for (unsigned byte = 0; byte < nBytes; ++byte) {
    remainder ^= message[byte];
    for (unsigned bit = 0; bit < 8; ++bit)
      remainder = (remainder & 0x80) ? (uint8_t)((remainder << 1) ^ polynomial) : (uint8_t)(remainder << 1);
  }
  return remainder;
}
static inline int add_bytes(uint8_t const message[], unsigned num_bytes) {
  int result = 0;
  for (unsigned i = 0; i < num_bytes; ++i) result += message[i];
  return result;
}
static inline int getbit(const bitbuffer_t *b, unsigned pos) { return (b->bb[0][pos / 8] >> (7 - pos % 8)) & 1; }
static inline unsigned bitbuffer_search(bitbuffer_t *bitbuffer, unsigned row, unsigned start, const uint8_t *pattern, unsigned pattern_bits_len) {
  (void) row;
  unsigned len = bitbuffer->bits_per_row[0];
  for (unsigned pos = start; pos + pattern_bits_len <= len; ++pos) {
    unsigned i = 0;
    for (; i < pattern_bits_len; ++i)
      if (getbit(bitbuffer, pos + i) != ((pattern[i / 8] >> (7 - i % 8)) & 1)) break;
    if (i == pattern_bits_len) return pos;
  }
  return len;
}
static inline void bitbuffer_extract_bytes(bitbuffer_t *bitbuffer, unsigned row, unsigned pos, uint8_t *out, unsigned len) {
  (void) row;
  std::memset(out, 0, (len + 7) / 8);
  for (unsigned i = 0; i < len; ++i)
    if (pos + i < sizeof(bitbuffer->bb[0]) * 8 && getbit(bitbuffer, pos + i)) out[i / 8] |= 0x80 >> (i % 8);
}
#define decoder_logf(...) ((void) 0)
#define decoder_logf_bitbuffer(...) ((void) 0)
#define decoder_logf_bitrow(...) ((void) 0)
static inline data_t *data_make(const char *key, const char *pretty, ...) {
  (void) pretty;
  data_t *d = new data_t;
  va_list ap;
  va_start(ap, pretty);
  while (key) {
    bool skip = false;
    int type = va_arg(ap, int);
    if (type == DATA_COND) { int cond = va_arg(ap, int); skip = !cond; type = va_arg(ap, int); }
    if (type == DATA_FORMAT) { (void) va_arg(ap, const char *); type = va_arg(ap, int); }
    if (type == DATA_INT) { int v = va_arg(ap, int); if (!skip) d->num[key] = v; }
    else if (type == DATA_DOUBLE) { double v = va_arg(ap, double); if (!skip) d->num[key] = v; }
    else if (type == DATA_STRING) { const char *v = va_arg(ap, const char *); if (!skip) d->str[key] = v; }
    key = va_arg(ap, const char *);
    if (key) pretty = va_arg(ap, const char *);
  }
  va_end(ap);
  return d;
}
static inline void decoder_output_data(r_device *decoder, data_t *data) { decoder->out = data; }
