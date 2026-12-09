# Changelog — FOTA-Client-ESP32

All notable changes are documented here.
Format: [Keep a Changelog](https://keepachangelog.com/en/1.0.0/).
Versioning: [Semantic Versioning](https://semver.org/).

---

## Unreleased

- Target pinned PlatformIO espressif32 / Arduino-ESP32 2.x, with an optional pioarduino Arduino-ESP32 3.x build.
- Use ArduinoHttpClient through a borrowed Arduino `Client` for every request. Applications now configure TLS directly; FotaClient's TLS credential setters and concrete ESP32 network overloads were removed.
- Remove automatic transport creation, RTTI, full firmware buffering, and permanent empty PEM arrays. Stream direct OTA with a configurable 1 KiB buffer and compile out unused SD support and log messages.
- Require signatures by default, validate response/image lengths and resumed ranges, restrict credentials to the backend origin, and bound stalled responses.
- Support both bundled mbedTLS API generations and correct explicit ES256 JWT signing to use a P-256 key, RNG, and JOSE signature encoding.
- Add portable C version ordering, protocol documentation/schema, shared vectors, sanitizer regressions, SDK compile targets, and CI.
