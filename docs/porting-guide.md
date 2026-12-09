# Porting guide

For another Arduino network library, provide an already configured TLS-capable `Client` and keep it alive. Implement the standard hostname `connect`, `available`, byte/buffer `read`, `write`, `stop`, and `connected` methods correctly. Buffered bytes must remain readable after the remote end closes. Configure connection deadlines on the concrete transport. FOTA uses no Wi-Fi, Ethernet, modem, or TLS methods on that instance.

For Arduino-ESP32 versions, use the mbedTLS bundled by Espressif. The current compatibility branches select mbedTLS 2 `_ret` hash functions versus mbedTLS 3 functions, and the corresponding key parse/sign signatures. Keep firmware signature bytes/preimage stable when changing a backend. Do not silently switch from the existing double-hash signature protocol to signing a complete manifest; introduce a versioned protocol with new test vectors.

For another framework/device, start with `src/core/FotaVersion.c`, compiled as C99 with no vendor headers. Add a storage adapter that cannot activate a partially written or unverified image, a crypto adapter, a transport adapter with bounded reads, and a system/boot-confirmation adapter. Move Arduino-specific JSON and orchestration out of the shared core before claiming native ESP-IDF or other-framework support. Define how update state is persisted across reset before adding portable resume logic.

Verification should include malformed and oversized metadata, invalid signatures, interrupted downloads, wrong ranges, a full OTA slot, power loss during erase/write/commit, and failed first boots. Host tests cover protocol handling, not the physical flash or bootloader. Actual Wi-Fi/Ethernet/GSM TLS interoperability and rollback require device tests.
