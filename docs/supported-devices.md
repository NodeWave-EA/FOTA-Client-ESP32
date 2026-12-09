# Supported targets and validation

| Environment | SDK target | Purpose |
| --- | --- | --- |
| `az-delivery-devkit-v4` | Arduino 2.0.17 / IDF 4.4.7, ESP32 | Default Wi-Fi application |
| `esp32-generic-client` | Same | Full update path linked through a direct Arduino Client subclass |
| `esp32-s3` | Same, S3 | SDK compatibility compile |
| `esp32-c3` | Same, C3 | RISC-V SDK compatibility compile |
| `esp32-sd` | Same | SD staging path compile |
| `esp32-clients` | Same | Transport injection example |
| `esp32-pioarduino` | Arduino 3.3.11 / IDF 5.5.5, ESP32 | Optional Wi-Fi application |
| `esp32-generic-client-idf5` | Same | Full update path linked through generic Client |

These are compile targets. They do not establish that hardware OTA, modem TLS, power-failure recovery, or boot rollback has been exercised. S2 and other family members may work when their Arduino core supports them, but no untested chip list is advertised in package metadata. Native ESP-IDF, ESP8266, STM32, RP2040, Nordic, Python bindings, and Linux OTA are future work.

`python3 tests/host/run.py` compiles the real ArduinoHttpClient dependency against a small host shim for Arduino interfaces. It exercises supplied-client ownership, HTTPS parsing, redirect token scoping, download-size/range rejection, response truncation, chunked metadata, POST framing, and header/body timeouts with AddressSanitizer and UndefinedBehaviorSanitizer. Python loads the portable C version comparator and runs the shared JSON vectors. No attached device or backend is required.

Use separate CI jobs or isolated PlatformIO package caches for the IDF 4 and pioarduino builds. Those platforms install incompatible frameworks under the same package names; a mixed local cache can need package reinstallation before switching frameworks.
