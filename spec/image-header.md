# Image format

The current implementation downloads the native Espressif application `.bin` produced by the selected SDK. It adds no custom image header or trailer. The digest covers the exact binary. `esp_ota_end()` validates the SDK image before the update partition is selected for boot. Flash capacity and partition layout come from the target device, not from portable core code.

A future common header must be versioned, specify byte order and signed boundaries, and have fixtures shared by firmware and packaging tools. Do not prepend a custom header to the current image without an explicit decoder before `esp_ota_write()`.
