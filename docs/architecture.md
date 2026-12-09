# Architecture and proposed directory review

The proposed separation of protocol, portable logic, hardware adapters, framework bindings, and tools is a sound long-term direction. Creating every proposed directory now would imply support that does not exist and leave the main library harder to navigate. Keep working implementations small and extract interfaces when another implementation needs them.

| Proposed area | Recommendation |
| --- | --- |
| `spec/` and shared vectors | Add now. Describe the existing protocol precisely, including its signature preimage and omissions. Version incompatible protocol changes. |
| `core/` | Portable C is a good common denominator. Keep Arduino `String`, `Client`, JSON types, mbedTLS contexts, and Espressif types outside it. This refactor starts with a C99 version comparator in `src/core/`. Extract validated manifest models and state transitions next. |
| `hal/` | Prefer a few coarse contracts: image storage transaction, streamed transport, digest/signature verification, persistent state, and system hooks. Flash/partition/rollback are closely coupled; avoid six interfaces before a second port proves their value. Define ownership, error mapping, maximum sizes, cancellation, and power-loss behavior. |
| `ports/` | Organize around actual SDK/driver implementations. `esp32/` may share Espressif OTA code between Arduino and ESP-IDF. Family-specific subdirectories are useful when flash APIs or boot contracts differ. The rule “never shared” would duplicate stable SDK adapters. |
| `transports/` | Keep protocol transports independent of network bearers. HTTP over a supplied Arduino `Client` already covers Wi-Fi, Ethernet, and GSM. Add MQTT/CoAP only with concrete requirements. |
| `security/` | Keep crypto backends outside portable core; use framework-supplied mbedTLS for ESP32. A second bundled crypto stack increases flash, RAM, and maintenance costs. |
| `bindings/` | Keep public API/language adaptation and package/build metadata here. Avoid repeating chip-specific drivers under every framework. MicroPython bindings should call the C core or proven SDK port. |
| `bootloader/` | Add only for code maintained by this project. Integrate Espressif's bootloader through documented build settings. |
| `server/` | Prefer an independently released backend, or a small reference fixture server. Its OpenAPI contract and client protocol must agree. |
| `tools/`, docs, CI | Add tools as implemented. CI should test portable vectors separately from SDK compile matrices and actual device tests. Assign CODEOWNERS when maintainers exist. |

A staged layout keeps Arduino's recursive `src/` packaging intact:

```text
spec/                         protocol, schema, shared vectors
src/
  FotaClient.h/.cpp            current Arduino facade and orchestration
  core/                       portable C, currently version comparison
  net/                        Arduino Client + ArduinoHttpClient adapter
  crypto/                     bundled mbedTLS adapter
  storage/, pki/, watchdog/    current ESP32 adapters
  types/, verify/, auth/, ... current supporting modules
examples/                     small application-owned transport examples
tests/                       host regressions and SDK compile application
docs/                        architecture, porting, supported targets
CMakeLists.txt                portable core only
```

When a second framework is implemented, move the Espressif adapters into `src/ports/esp32/`, split the Arduino facade and HTTP adapter into `src/bindings/arduino/`, and add real C interface headers beside the core. Use forwarding public headers to preserve includes. Keeping physical source under `src/` avoids duplicate source trees and custom Arduino packaging. A larger multi-package monorepo can eventually adopt the proposed top-level `core/ports/bindings` tree and generate release packages from it.

Resume persistence and rollback are not entirely portable algorithms: core can choose transitions, but ports must implement atomic commit, boot confirmation, partition limits, and power-loss recovery. Test those contracts using fault injection. Linux A/B root filesystems and MCU app slots need different port contracts; avoid assuming that one flash HAL models both.

This revision does not claim a portable update engine, ESP-IDF component, generic bootloader, filesystem OTA, chunk verification protocol, or other-device support. It creates a transport boundary and a small tested portable core without adding empty backend skeletons.
