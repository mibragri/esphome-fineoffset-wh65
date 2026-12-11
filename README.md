# ESPHome component for the Fine Offset WH65 weather array

Receive a Fine Offset WH65 7-in-1 outdoor array directly with an ESP32 and a CC1101 radio, without a vendor gateway. The array is sold by Ecowitt and other brands. The component builds on ESPHome's own [`cc1101`](https://esphome.io/components/cc1101/) component in packet mode and adds the WH65 decoder.

**Status: early.** The decoder is tested on the host against the example packets in rtl_433. Reception on radio hardware is not yet validated.

## Why

Gateways of the GW1100 series are affected by [CVE-2022-35122](https://nvd.nist.gov/vuln/detail/CVE-2022-35122): device and Wi-Fi passwords can be read without authentication. This component lets you take the gateway off your network and receive the outdoor array with firmware you build yourself. The example configuration has no web server, no captive portal and no MQTT. The native API and OTA updates are encrypted.

## What you get

| Sensor | Unit | Notes |
|---|---|---|
| `temperature` | °C | |
| `humidity` | % | |
| `wind_speed` | m/s | average |
| `wind_gust` | m/s | |
| `wind_direction` | ° | |
| `rain` | mm | tip counter as `total_increasing`; it resets when the array's batteries are changed |
| `uv_index` | | from the raw UV value, using rtl_433's table |
| `illuminance` | lx | |
| `battery_low` | | binary sensor |
| `signal_strength` | dBm | RSSI of the last accepted packet, useful for placing the antenna |

Every sensor is optional. If no valid packet arrives within `timeout` (default 5 min), all values become unknown, so automations do not act on stale data.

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

See [`example.yaml`](example.yaml) for a complete configuration. The parts specific to this component:

```yaml
external_components:
  - source: github://mibragri/esphome-fineoffset-wh65@main
    components: [fineoffset_wh65]

cc1101:
  id: radio
  # ... radio settings as in example.yaml
  packet_mode: true
  packet_length: 17

fineoffset_wh65:
  cc1101_id: radio
  # sensor_id: 0x5A   # optional, see below
  # timeout: 5min
  temperature:
    name: Temperature
  wind_gust:
    name: Wind gust
```

**Radio settings.** Fine Offset sensors use 2-FSK at about 17.24 kbit/s with the sync word 0x2DD4. Use 868.35 MHz rather than 868.3 MHz: a receiver tuned exactly to 868.3 MHz sits on one FSK tone and was reported deaf ([rtl_433 #2072](https://github.com/merbanan/rtl_433/issues/2072)). The WH65 payload after the sync word is 17 bytes.

**Sensor ID.** The array picks a new ID whenever its batteries are changed. Without `sensor_id`, the component learns the ID of the first valid packet. If that sensor stays silent for longer than `timeout` and a different ID appears, it switches to the new ID and logs a warning. While your sensor is alive, packets from other WH65 arrays in range are ignored. Set `sensor_id` to pin one ID.

**WH24 is not supported.** WH24, WH65 and WS69 share the family code 0x24. rtl_433 tells them apart by preamble length, which a packet-mode radio does not deliver. This component always applies the WH65 factors: 0.51 m/s per wind count and 0.254 mm per rain tip.

## Tests

```sh
tests/run.sh
```

The host tests decode the example payloads from rtl_433's source and check checksum rejection and value edges. CI also compiles `example.yaml` against the pinned ESPHome version and against the latest release every week, to catch breaking ESPHome changes early.

## Credits and licence

The decoder is a port of the WH24/WH65 decoder in [rtl_433](https://github.com/merbanan/rtl_433) (`src/devices/fineoffset.c`). Its authors are Tommy Vestermark and Christian W. Zuckschwerdt; the original protocol analysis was done by the rtl_433 contributors.

Licensed under the GNU General Public License, version 2 or later, like rtl_433. See [LICENSE](LICENSE).

This project is not affiliated with Fine Offset or Ecowitt.
