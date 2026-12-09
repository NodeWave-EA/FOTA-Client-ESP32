# FOTA Client for Arduino-ESP32

Streams HTTPS firmware into an inactive ESP32 OTA partition through an application-owned Arduino `Client`. Wi-Fi, Ethernet, and cellular transports use the same API. The library never creates a transport, detects its concrete type, configures TLS, or changes network interfaces.

```cpp
#include <WiFiClientSecure.h>
#include <FotaClient.h>

WiFiClientSecure transport;
fota::fota_client updater(transport);

void setup() {
    // Connect Wi-Fi and synchronize the clock in your application first.
    transport.setCACert(server_root_ca_pem);
    updater.begin("https://updates.example.com", "my-board", "1.0.0", token, device_id);
    updater.set_public_key(firmware_signing_public_key_pem);
    updater.mark_healthy(); // Only after your application's boot self-tests pass.
}

void loop() {
    updater.tick(); // Synchronous: an update can block until it finishes or times out.
}
```

Any TLS-capable implementation deriving from Arduino `Client` can replace `WiFiClientSecure`. Configure its CA, hostname verification, SNI, mutual TLS, connection timeout, modem, and network connection using that library's API. `Client` exposes none of those settings, so FOTA cannot verify that a supplied client actually provides TLS. A plain TCP client connected to port 443 is insufficient. Keep the client alive for the updater's lifetime and give FOTA exclusive use during requests. Calls and callbacks must run on one task; callbacks should not mutate transports or initiate other FOTA network operations.

The HTTP implementation is [ArduinoHttpClient](https://github.com/arduino-libraries/ArduinoHttpClient), maintained by Arduino. Firmware hashing/signature verification uses the mbedTLS bundled with Espressif's framework. Flashing and rollback use Espressif's `esp_ota_*` APIs; no separate OTA or TLS library is required. ArduinoJson remains the only dependency outside Arduino/Espressif ownership.

## Build

The default PlatformIO environment pins `espressif32@6.10.0`, Arduino-ESP32 2.0.17, and ESP-IDF 4.4.7. The optional pioarduino environment pins `55.03.311`, Arduino-ESP32 3.3.11, and ESP-IDF 5.5.5. These are reproducible compatibility targets, not claims about the latest releases. See the [PlatformIO release](https://github.com/platformio/platform-espressif32/releases/tag/v6.10.0) and [pioarduino release](https://github.com/pioarduino/platform-espressif32/releases/tag/55.03.311).

```sh
pio run -e az-delivery-devkit-v4
pio run -e esp32-generic-client-idf5
python3 tests/host/run.py
```

Copy `include/FotaUserConfig.h.example` to `include/FotaUserConfig.h` and configure your backend, hardware identifier, credentials, and CA. Add your local configuration to your application's ignore rules. Settings must be visible to every library translation unit through the include path or compiler flags. The Basic sketch refuses network operations until a CA and valid clock are available. The default configuration contains no usable credentials. Use a partition table with two OTA application slots and `otadata`; the image must fit the inactive slot.

The repository builds its examples as applications and consumes itself through PlatformIO's `symlink://.` dependency. Library source stays in `src/`. C++17 is required, including when used through Arduino CLI/IDE (`compiler.cpp.extra_flags=-std=gnu++17`). For Arduino sketches, copy Basic's `main.cpp` into your sketch folder alongside a matching `.ino` file.

## Download and verification contract

- HTTPS URLs only, including redirects. Redirects are capped; API bearer tokens stay within the configured backend origin and are permanently dropped after a redirect crosses origins. Pre-signed storage URLs on other origins receive no backend token.
- Firmware responses must include a positive `Content-Length`, use identity encoding, and match `file_size`. Chunked firmware responses are rejected. JSON metadata can be chunked when the server closes the requested `Connection: close` connection. IPv6 literal URLs are not currently supported.
- Default streaming buffer: 1 KiB on the heap for direct OTA. The whole firmware is never buffered. Responses, URL lengths, and header totals have configurable bounds. Connect/TLS timeouts remain the supplied transport's responsibility; FOTA bounds response inactivity.
- SHA-256 verification is always performed. Signature verification defaults to required; missing signatures/keys fail the update. `set_verify_signature(false)` explicitly selects checksum-only operation. ECDSA P-256 and RSA-2048 PKCS#1 v1.5/SHA-256 are supported by the bundled backend. Ed25519 is not advertised as supported.
- Bytes are written only into the inactive partition. The boot partition is selected after the exact byte count, digest, signature, and Espressif image validation succeed. Power loss before commit leaves the current boot selection unchanged.
- Version ordering accepts unsigned `major.minor.patch` with optional `v`/`V`. Malformed versions, prerelease/build suffixes, and downgrades are rejected. This is application version policy; hardware anti-rollback requires separate secure-boot/eFuse configuration.
- Signing keys may be pinned or fetched over the caller's authenticated TLS connection. Fetching is not an independent trust anchor. `public_key_id`, when supplied, must match the fetched key ID.

For compatibility with the pre-refactor client, signature verification uses `SHA256(SHA256(image))`. Confirm that your signing service uses this convention before deployment; see [the protocol](spec/protocol.md). The supplied `openapi.json` uses `checksum` in its example while the existing implementation used `hash`; both names are accepted. Hardware is checked if the backend supplies `hardware_model`. This retained verification scheme does not authenticate the whole manifest or its hardware/version metadata. The supplied OpenAPI describes manifest signing without specifying the signature preimage, so it does not resolve that server-side contract.

## Optional behavior

`set_network_clients(&primary, &fallback)` retains the optional dual-client health/latency selection. The application configures and connects both clients. A single configured client is used without a health probe. This is selection before an attempt, not seamless failover of an open download.

SD staging is compiled only with `FOTA_USE_SD_TEMP=1`. Mount `SD` in the application using its board-specific pins. The `esp32-sd` environment compiles the real staging path using the generic-client smoke application; it does not require an attached card to build. HTTP range resumes validate `Content-Range`; a server returning 200 restarts the file. A stale staged image fails full digest/signature verification and is discarded. SD staging is not an atomic filesystem transaction.

`set_check_interval(0)` disables automatic checks. Other intervals are clamped to at least 30 seconds. `FOTA_REBOOT_ON_SUCCESS` defaults to 1. If reboot is disabled, a committed updater stays in `done` and waits for the application to restart. Rollback health confirmation requires an ESP32 bootloader built with `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE`; a macro in this library cannot enable it. Call `tick()` regularly while health confirmation is pending, and call `mark_healthy()` only after self-tests pass. The default health window is 60 seconds.

Certificates are allocated only when provisioned, avoiding the previous 8 KiB of permanent empty PEM buffers. The HTTP transports borrow the authentication token from one owner. Debug messages are compiled out above `FOTA_LOG_LEVEL`; the level mapping is 0 error, 1 warn, 2 info, 3 debug, 4 verbose, 5 none. Runtime logger settings cannot restore messages compiled out of the binary.

## Migration and extension

`set_ca_cert()`, `set_client_cert()`, and `set_client_key()` were removed from `fota_client` and its HTTP helper. Set TLS credentials on the supplied transport itself. Values loaded through `get_pki()` are available to your provisioning code but are not automatically installed into a transport. DeviceAuth's JWT helper is an explicit P-256 signing utility; network requests use the token supplied through `begin()`/`set_auth_token()`. Obtain and refresh backend-issued device tokens in the application.

See [architecture and directory review](docs/architecture.md), [porting guidance](docs/porting-guide.md), and [supported targets and validation](docs/supported-devices.md). Only Arduino-ESP32 is implemented today.
