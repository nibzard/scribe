// ABOUTME: TEST ONLY. BLE keyboard spike of docs/plans/ble-keyboard.md, Phase 0. Not for a release.
// ABOUTME: Starts the probe. Call it after nvs_flash_init().
#pragma once

// TEST ONLY: scans for HID keyboards over BLE, connects, logs the GATT table, and logs the
// boot keyboard reports. The probe leaves no bond on the device.
void ble_probe_start();
