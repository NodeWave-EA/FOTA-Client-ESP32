# Current Arduino-ESP32 FOTA protocol

This records the existing client's expected backend contract. The server implementation has not been verified here. It is not a new cross-platform protocol version.

`GET /api/v1/ota/check?hardware=<model>&version=<version>[&device_id=<id>]` returns the update manifest. `update_available=false` needs no image fields. Query values are URL encoded by the client. When supplied, `hardware_model` must match the requested model. `hash` is a 64-digit SHA-256 hex digest; `checksum` is accepted as a backend compatibility alias. File size must be positive, bounded by configuration, and fit the inactive OTA slot. See `manifest.schema.json`.

Firmware URLs must be HTTPS and return identity-encoded bytes with `Content-Length`. Fresh requests require 200. Resumes accept 206 only when `Content-Range: bytes start-end/total` starts at the requested offset, ends at `total-1`, matches the response length, and agrees with the expected total. A 200 response to a resume restarts SD staging. Redirects retain Range but never permit a scheme downgrade. Backend bearer credentials are restricted to the configured backend origin; credentials are dropped permanently after crossing origins.

`GET /api/v1/firmware/public-key` returns `public_key_pem` and, when the manifest identifies a key, a matching `key_id` (or `public_key_id`). The TLS client authenticates this response. Pin a key in the application for an independent firmware-signing trust anchor. `POST /api/v1/ota/device/progress` reports `device_id`, `target_version`, `status`, and optional `error_message`.

Legacy signature convention:

1. `digest = SHA256(exact downloaded binary bytes)`.
2. Manifest `hash`/`checksum` equals hex(digest).
3. For `ECDSA_P256` or `RSA_SHA256`, verify the signature against `SHA256(digest)`.
4. ECDSA signatures are base64-encoded ASN.1 DER over P-256; RSA uses PKCS#1 v1.5 with SHA-256. Signature algorithm must match the supplied key type.

The second hash preserves the pre-existing client verification code, which expects the signing service to sign the 32 digest bytes as a message. Metadata such as hardware, version, URL, and campaign ID is protected by the authenticated TLS session, not by that firmware signature. Signing complete canonical manifests would require a separately versioned contract. Ed25519 is unsupported by these tested bundled backends.

Signature verification is required by default. Explicit checksum-only mode skips signatures but still verifies SHA-256. Downloaded images are not committed until verification and Espressif image validation succeed. Automatic confirmation/rollback depends on the installed bootloader's configuration, not only on client code.

Version vectors define a numeric three-component release policy, not the full SemVer prerelease/build grammar. `expires_in` is informational in this implementation; expired object URLs are rejected by storage and a retry fetches a fresh manifest. There is no locally persisted URL expiry timer or cryptographically authenticated manifest expiry.
