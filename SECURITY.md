# Security

## Reporting

Please report vulnerabilities privately through GitHub: Security tab → "Report a vulnerability". Do not open a public issue for them.

## What this component does and does not protect

- It runs on firmware you build yourself, so none of the vendor gateway's network services exist on the device. What the device exposes depends on your ESPHome configuration; the example has no web server, no captive portal and no MQTT, and encrypts the native API and OTA.
- **The 868 MHz radio link is not authenticated.** Fine Offset sensors send in the clear, and anyone in range can transmit packets in the same format. The component limits the effect: it uses one learned or configured sensor ID and never changes it on its own, it rejects frames with wrong checksums, and it reports values outside the sensor's documented ranges as unknown. It cannot tell a well-formed forged packet with the right ID from a real one.
- Do not let anything with physical effect (awnings, heating, irrigation) rely on these readings alone.
