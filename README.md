# ESPHome component for the Fine Offset WH65 weather array

Receive a Fine Offset WH65 7-in-1 outdoor array directly with an ESP32 and a CC1101 radio, without a vendor gateway. The array is sold by Ecowitt and other brands. The component builds on ESPHome's own [`cc1101`](https://esphome.io/components/cc1101/) component in packet mode and adds the WH65 decoder.

**Status: early.** The decoder agrees with rtl_433's own decoder on about 1.2 million generated packets (see Tests). Reception on radio hardware is not yet validated, and the radio settings below are not yet measured.

## Why

Gateways of the GW1100 series are affected by [CVE-2022-35122](https://nvd.nist.gov/vuln/detail/CVE-2022-35122): device and Wi-Fi passwords can be read without authentication. This component lets you take the gateway off your network and receive the outdoor array with firmware you build yourself. The example configuration has no web server, no captive portal and no MQTT. The native API and OTA updates are encrypted.

**The radio link itself is not authenticated.** Anyone in range can transmit packets in this format. The component therefore learns one sensor ID and never changes it on its own (see below), and it drops values outside the sensor's documented ranges. Do not let anything with physical effect rely on these readings alone.

## What you get

| Sensor | Unit | Notes |
|---|---|---|
| `temperature` | °C | −40 to 60 °C; outside that the value is unknown |
| `humidity` | % | up to 100 % |
| `wind_speed` | m/s | average |
| `wind_gust` | m/s | |
| `wind_direction` | ° | 0 to 359° |
| `rain` | mm | the array's tip counter, as `total_increasing`; it restarts only after a cold start of the array |
| `uv_index` | | from the raw UV value, using rtl_433's table |
| `illuminance` | lx | up to 300,000 lx |
| `battery_low` | | binary sensor |
| `signal_strength` | dBm | RSSI of the last accepted packet, useful for placing the antenna |

Diagnostics, all optional:

| Option | What it shows |
|---|---|
| `active_sensor_id` | the sensor ID in use |
| `foreign_sensor_id` | the last other ID heard, for example a neighbour's array, or yours after a battery change; while learning with two arrays in range, one of them |
| `packets_received`, `packets_rejected`, `packets_foreign`, `packets_other` | counters, published every minute: packets used; checksum errors; valid packets not used (other IDs, and every packet while learning); frames whose first byte is not 0x24 (other Fine Offset types, and noise that happened to match the sync word) |
| `radio_ok` | binary sensor; off when ESPHome's `cc1101` component has failed at start, for example because the module is not found |

`radio_ok` does not notice a radio that stops receiving later. The counters do: with a working radio, `packets_other` keeps growing from noise alone, so if all four counters stop growing, the radio is deaf. The component does not re-initialise the radio by itself; restart the device.

If no valid packet arrives within `timeout` (default 5 min, at least 60 s; the array sends about every 16 s), every value becomes unknown, including `battery_low`, so automations do not act on stale data.

## Hardware

- An ESP32. The example uses an ESP32-S3; any ESP32 supported by ESPHome's `cc1101` component should work.
- A CC1101 module **tuned for 868 MHz**. Many cheap modules are 433 MHz only. Fit a proper 868 MHz antenna: range depends on it more than on anything else.

Example wiring (ESP32-S3):

| CC1101 | ESP32-S3 |
|---|---|
| SCK | GPIO12 |
| MOSI (SI) | GPIO11 |
| MISO (SO) | GPIO13 |
| CSN | GPIO10 |
| GDO0 | GPIO9 |
| VCC | 3V3 |
| GND | GND |

## Configuration

See [`example.yaml`](example.yaml) for a complete configuration. Pin a released version:

```yaml
external_components:
  - source: github://mibragri/esphome-fineoffset-wh65@v0.2.0
    components: [fineoffset_wh65]

cc1101:
  id: radio
  # ... radio settings as in example.yaml
  packet_mode: true
  packet_length: 17

fineoffset_wh65:
  id: wh65
  cc1101_id: radio
  # sensor_id: 0x5A   # optional, see below
  # timeout: 5min
  temperature:
    name: Temperature
  wind_gust:
    name: Wind gust

button:
  - platform: template
    name: Relearn sensor
    on_press:
      - lambda: id(wh65).relearn();
```

**Radio settings.** Fine Offset sensors use 2-FSK at about 17.24 kbit/s with the sync word 0x2DD4 (rtl_433). The WH65 payload after the sync word is 17 bytes. The CC1101's carrier has to sit between the two FSK tones; for 868 MHz sensors these were reported at about 868.3 and 868.4 MHz ([rtl_433 #2072](https://github.com/merbanan/rtl_433/issues/2072), measured on a WS90 with an SDR), hence 868.35 MHz. The deviation of 35 kHz is an assumption until measured. The component checks at build time that the referenced `cc1101` uses packet mode, a length of 17, sync word 2D D4 with 16/16 sync, 2-FSK, and no CRC or whitening, because any other setting fails silently on air.

**Sensor ID.** The array may pick a new ID when its batteries are changed (rtl_433: "set on battery change"). With `sensor_id` set, only that ID is used. Without it, the component learns an ID once that ID was heard at least three times, learning has run for at least three minutes, and **no other ID was heard in the last 30 minutes**. With one array in range that takes three minutes. Every ID counts, even when all four tracking slots are full. Learning state is kept in memory only, so after a restart the 30 minutes count from start-up. While another array is heard at least every 30 minutes, nothing is learned: the log names the IDs, `foreign_sensor_id` shows another one, and you set `sensor_id` to yours. Once learned and stored, the ID is kept across restarts and **never switches on its own**, not even while your sensor is silent, so a neighbour's or a spoofed array cannot take over. After a battery change, put the array back on air first, then call `relearn()` (the button in the example) and check `active_sensor_id`: if your array stays silent for the whole time while only a neighbour's sends, the neighbour's ID is learned. Once you know your ID, setting `sensor_id` is the safest choice. If storing or clearing the ID fails, the receiver logs an error and retries every minute; until then a restart may bring back the previous state.

**Rain total.** The receiver allows two tips plus one per three seconds since the last accepted reading, including when the counter wraps from 65,535 to zero. It holds back the first reading after startup or `relearn()` and any implausible change until the next packet confirms it under the same rule. A timeout makes rain unknown but keeps the last accepted count, so a plausible reading restores the total immediately.

**WH24 is not supported.** WH24, WH65 and WS69 share the family code 0x24. rtl_433 tells them apart by preamble length, which a packet-mode radio does not deliver. This component always applies the WH65 factors: 0.51 m/s per wind count and 0.254 mm per rain tip.

## Tests

```sh
tests/run.sh          # host tests, any sanitizer finding fails the run
tests/config_test.py  # needs esphome; checks that wrong radio settings are rejected
```

- `tests/test_wh65_decode.cpp`: rtl_433's example payloads and payloads built from its field layout, including range limits.
- `tests/test_component.cpp`: ID learning (alone, with two arrays alternating, with a lossy link, with a rarely heard neighbour, with more IDs than it tracks), restart, no automatic switch, relearn, pinning, timeout, clock wrap, diagnostics, against stand-in ESPHome headers.
- `tests/differential/`: runs rtl_433's own WH24/WH65 decoder, copied unchanged, next to this one on about 1.2 million generated frames (valid, random, single and double bit errors, every UV and temperature value). The only allowed difference is the range limit above.

CI runs all of them and compiles `example.yaml` against the oldest supported ESPHome release (2026.11.0) and the latest one, also weekly, to catch breaking ESPHome changes early.

## Credits and licence

The decoder is a port of the WH24/WH65 decoder in [rtl_433](https://github.com/merbanan/rtl_433) (`src/devices/fineoffset.c`). Its authors are Tommy Vestermark and Christian W. Zuckschwerdt; the original protocol analysis was done by the rtl_433 contributors.

Licensed under the GNU General Public License, version 2 or later, like rtl_433. See [LICENSE](LICENSE).

This project is not affiliated with Fine Offset or Ecowitt.
